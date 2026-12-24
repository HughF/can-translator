/* CAN translator firmware for the CH32V307RCT6.
 *
 * Everything that decides what happens to a frame is in ../../core, which is also built
 * into the PC tool. This file is the hardware side: two CAN controllers, USB serial,
 * flash storage for the configuration, inputs, outputs, LEDs and the watchdog.
 *
 * NOT YET RUN ON A CHIP. See ../README.md for the bring-up list. */
#include "ch32fun.h"
#include <string.h>
#include "fsusb.h"
#include "ch20x_30x_flash.h"
#include "board.h"
#include "../../core/ctr_proto.h"

/* ch32fun's CH32V30x interrupt list leaves these out. Numbers from the vector table
 * (ETH 77, ETH wake-up 78, then CAN2, then USBFS 83), as in WCH's own header. */
#define CAN2_TX_IRQn  79
#define CAN2_RX0_IRQn 80
#define CAN2_SCE_IRQn 82

#define RXQ 256 /* frames, both buses together, in arrival order */
#define TXQ 64  /* frames per bus */
#define TX_STALE_MS 50

typedef struct { ctr_frame f; uint32_t ms; } rx_item;

static volatile uint32_t ms_now;
static rx_item rxq[RXQ];
static volatile uint16_t rx_head, rx_tail;

typedef struct {
	CAN_TypeDef *can;
	ctr_frame q[TXQ];
	volatile uint16_t head, tail;
	volatile uint32_t last_ok_ms; /* last time a frame left, or the queue was empty */
	volatile uint8_t mode;
	volatile ctr_can_stats st;
} canbus;

static canbus bus[2];
static ctr_app app;

/* ---- time ---------------------------------------------------------------- */

void SysTick_Handler(void) __attribute__((interrupt));
void SysTick_Handler(void)
{
	SysTick->CMP += DELAY_MS_TIME;
	SysTick->SR = 0;
	ms_now++;
}

static void time_init(void)
{
	SysTick->CTLR = 0;
	SysTick->CMP = DELAY_MS_TIME - 1;
	SysTick->CNT = 0;
	SysTick->CTLR = SYSTICK_CTLR_STE | SYSTICK_CTLR_STIE | SYSTICK_CTLR_STCLK;
	NVIC_EnableIRQ(SysTick_IRQn);
}

/* ---- CAN ----------------------------------------------------------------- */

static uint32_t pclk1(void)
{
	static const uint8_t div[8] = {1, 1, 1, 1, 2, 4, 8, 16};
	return FUNCONF_SYSTEM_CORE_CLOCK / div[(RCC->CFGR0 >> 8) & 7];
}

static void silent_pin(int b, int silent)
{
	funDigitalWrite(b ? PIN_CANB_S : PIN_CANA_S, silent ? FUN_HIGH : FUN_LOW);
}

/* Loads queued frames into free mailboxes. With TXFP set the controller sends mailboxes
 * in the order they were requested, so the queue order is kept. Interrupts must be off. */
static void tx_kick(canbus *c)
{
	while (c->tail != c->head) {
		uint32_t ts = c->can->TSTATR;
		int mb = (ts & CAN_TSTATR_TME0) ? 0 : (ts & CAN_TSTATR_TME1) ? 1 : (ts & CAN_TSTATR_TME2) ? 2 : -1;
		if (mb < 0) return;
		const ctr_frame *f = &c->q[c->tail];
		uint32_t ir = (f->flags & CTR_FF_EXT) ? (f->id << 3) | 4u : f->id << 21;
		if (f->flags & CTR_FF_RTR) ir |= 2u;
		c->can->sTxMailBox[mb].TXMDTR = f->dlc;
		c->can->sTxMailBox[mb].TXMDLR = (uint32_t)f->data[0] | (uint32_t)f->data[1] << 8 | (uint32_t)f->data[2] << 16 | (uint32_t)f->data[3] << 24;
		c->can->sTxMailBox[mb].TXMDHR = (uint32_t)f->data[4] | (uint32_t)f->data[5] << 8 | (uint32_t)f->data[6] << 16 | (uint32_t)f->data[7] << 24;
		c->can->sTxMailBox[mb].TXMIR = ir | CAN_TXMI0R_TXRQ;
		c->tail = (uint16_t)((c->tail + 1) % TXQ);
	}
}

static void tx_irq(canbus *c)
{
	uint32_t ts = c->can->TSTATR;
	static const uint32_t rqcp[3] = {CAN_TSTATR_RQCP0, CAN_TSTATR_RQCP1, CAN_TSTATR_RQCP2};
	static const uint32_t txok[3] = {CAN_TSTATR_TXOK0, CAN_TSTATR_TXOK1, CAN_TSTATR_TXOK2};
	for (int i = 0; i < 3; i++) {
		if (!(ts & rqcp[i])) continue;
		if (ts & txok[i]) { c->st.tx++; c->last_ok_ms = ms_now; }
		c->can->TSTATR = rqcp[i]; /* write 1 to clear */
	}
	tx_kick(c);
}

static void rx_irq(canbus *c, int b)
{
	if (c->can->RFIFO0 & CAN_RFIFO0_FOVR0) {
		c->st.rx_lost++;
		c->can->RFIFO0 = CAN_RFIFO0_FOVR0;
	}
	while (c->can->RFIFO0 & CAN_RFIFO0_FMP0) {
		uint32_t ir = c->can->sFIFOMailBox[0].RXMIR;
		uint32_t lo = c->can->sFIFOMailBox[0].RXMDLR, hi = c->can->sFIFOMailBox[0].RXMDHR;
		uint16_t next = (uint16_t)((rx_head + 1) % RXQ);
		if (next == rx_tail) {
			c->st.rx_lost++;
		} else {
			rx_item *it = &rxq[rx_head];
			it->ms = ms_now;
			it->f.bus = (uint8_t)b;
			it->f.flags = (uint8_t)(((ir & 4) ? CTR_FF_EXT : 0) | ((ir & 2) ? CTR_FF_RTR : 0));
			it->f.id = (ir & 4) ? ir >> 3 : ir >> 21;
			it->f.dlc = (uint8_t)(c->can->sFIFOMailBox[0].RXMDTR & 0xF);
			if (it->f.dlc > 8) it->f.dlc = 8;
			for (int i = 0; i < 4; i++) {
				it->f.data[i] = (uint8_t)(lo >> (8 * i));
				it->f.data[4 + i] = (uint8_t)(hi >> (8 * i));
			}
			rx_head = next;
			c->st.rx++;
		}
		c->can->RFIFO0 = CAN_RFIFO0_RFOM0;
	}
}

static void sce_irq(canbus *c)
{
	uint32_t e = c->can->ERRSR;
	if (e & CAN_ERRSR_BOFF) c->st.busoff++;
	c->st.errors++;
	c->can->STATR = CAN_STATR_ERRI; /* write 1 to clear */
}

void USB_HP_CAN1_TX_IRQHandler(void) __attribute__((interrupt));
void USB_LP_CAN1_RX0_IRQHandler(void) __attribute__((interrupt));
void CAN1_SCE_IRQHandler(void) __attribute__((interrupt));
void CAN2_TX_IRQHandler(void) __attribute__((interrupt));
void CAN2_RX0_IRQHandler(void) __attribute__((interrupt));
void CAN2_SCE_IRQHandler(void) __attribute__((interrupt));
void USB_HP_CAN1_TX_IRQHandler(void) { tx_irq(&bus[0]); }
void USB_LP_CAN1_RX0_IRQHandler(void) { rx_irq(&bus[0], 0); }
void CAN1_SCE_IRQHandler(void) { sce_irq(&bus[0]); }
void CAN2_TX_IRQHandler(void) { tx_irq(&bus[1]); }
void CAN2_RX0_IRQHandler(void) { rx_irq(&bus[1], 1); }
void CAN2_SCE_IRQHandler(void) { sce_irq(&bus[1]); }

/* Waits for the controller to enter or leave initialisation, but never for long: leaving
 * needs 11 recessive bits and a faulty bus may never give them. */
static int wait_inak(CAN_TypeDef *can, int want)
{
	for (uint32_t t = ms_now; ms_now - t < 20;)
		if (((can->STATR & CAN_STATR_INAK) != 0) == want) return 1;
	return 0;
}

static void h_can_config(void *ctx, int b, uint32_t bitrate, int mode)
{
	(void)ctx;
	canbus *c = &bus[b];
	uint32_t btr = 0;

	silent_pin(b, 1);
	c->can->INTENR = 0;
	c->mode = CTR_CAN_OFF;
	c->can->CTLR = (c->can->CTLR & ~(uint32_t)CAN_CTLR_SLEEP) | CAN_CTLR_INRQ;
	wait_inak(c->can, 1);
	__disable_irq();
	c->head = c->tail = 0;
	__enable_irq();
	c->can->TSTATR = CAN_TSTATR_ABRQ0 | CAN_TSTATR_ABRQ1 | CAN_TSTATR_ABRQ2;
	memset((void *)&c->st, 0, sizeof c->st);

	if (mode == CTR_CAN_OFF) return; /* stays in initialisation: takes no part in the bus */
	int err = ctr_can_timing(pclk1(), bitrate, &btr);
	if (err < 0 || err > 50) return; /* more than 0.5 % out: better off than disturbing the bus */

	c->can->BTIMR = btr | (mode == CTR_CAN_LISTEN ? CAN_BTIMR_SILM : 0);
	c->can->CTLR = CAN_CTLR_INRQ | CAN_CTLR_ABOM | CAN_CTLR_TXFP;
	c->can->CTLR &= ~(uint32_t)CAN_CTLR_INRQ;
	wait_inak(c->can, 0);
	c->last_ok_ms = ms_now;
	c->mode = (uint8_t)mode;
	c->can->INTENR = CAN_INTENR_TMEIE | CAN_INTENR_FMPIE0 | CAN_INTENR_FOVIE0 | CAN_INTENR_ERRIE |
	                 CAN_INTENR_EWGIE | CAN_INTENR_EPVIE | CAN_INTENR_BOFIE;
	silent_pin(b, mode != CTR_CAN_NORMAL);
}

static int h_can_tx(void *ctx, const ctr_frame *f)
{
	(void)ctx;
	canbus *c = &bus[f->bus];
	int r = -1;
	__disable_irq();
	uint16_t next = (uint16_t)((c->head + 1) % TXQ);
	if (c->mode == CTR_CAN_NORMAL && next != c->tail) {
		if (c->head == c->tail && (c->can->TSTATR & CAN_TSTATR_TME) == CAN_TSTATR_TME) c->last_ok_ms = ms_now;
		c->q[c->head] = *f;
		c->head = next;
		tx_kick(c);
		r = 0;
	} else if (c->mode == CTR_CAN_NORMAL) {
		c->st.tx_lost++;
	}
	__enable_irq();
	return r;
}

/* A frame that cannot be sent (nothing acknowledges it, or the bus is faulty) must not
 * sit in the queue and go out late: after TX_STALE_MS without a success everything
 * waiting on that bus is thrown away and counted. */
static void tx_watch(canbus *c)
{
	__disable_irq();
	int idle = c->head == c->tail && (c->can->TSTATR & CAN_TSTATR_TME) == CAN_TSTATR_TME;
	if (idle) {
		c->last_ok_ms = ms_now;
	} else if (c->mode == CTR_CAN_NORMAL && ms_now - c->last_ok_ms > TX_STALE_MS) {
		uint32_t ts = c->can->TSTATR;
		uint32_t n = (uint32_t)((c->head + TXQ - c->tail) % TXQ);
		n += !(ts & CAN_TSTATR_TME0) + !(ts & CAN_TSTATR_TME1) + !(ts & CAN_TSTATR_TME2);
		c->st.tx_lost += n;
		c->head = c->tail = 0;
		c->can->TSTATR = CAN_TSTATR_ABRQ0 | CAN_TSTATR_ABRQ1 | CAN_TSTATR_ABRQ2;
		c->last_ok_ms = ms_now;
	}
	__enable_irq();
}

static void h_can_stats(void *ctx, int b, ctr_can_stats *s)
{
	(void)ctx;
	canbus *c = &bus[b];
	__disable_irq();
	*s = c->st;
	__enable_irq();
	uint32_t e = c->can->ERRSR;
	s->state = (e & CAN_ERRSR_BOFF) ? 3 : (e & CAN_ERRSR_EPVF) ? 2 : (e & CAN_ERRSR_EWGF) ? 1 : 0;
	s->tec = (uint8_t)(e >> 16);
	s->rec = (uint8_t)(e >> 24);
}

static void can_init(void)
{
	bus[0].can = CAN1;
	bus[1].can = CAN2;
	RCC->APB1PCENR |= RCC_APB1Periph_CAN1 | RCC_APB1Periph_CAN2;
	AFIO->PCFR1 = (AFIO->PCFR1 & ~AFIO_PCFR1_CAN_REMAP) | AFIO_PCFR1_CAN_REMAP_REMAP2; /* CAN1 on PB8/PB9 */

	funPinMode(PIN_CANA_S, GPIO_CFGLR_OUT_10Mhz_PP);
	funPinMode(PIN_CANB_S, GPIO_CFGLR_OUT_10Mhz_PP);
	silent_pin(0, 1);
	silent_pin(1, 1);
	funPinMode(PB8, GPIO_CFGLR_IN_PUPD);
	funPinMode(PB12, GPIO_CFGLR_IN_PUPD);
	funDigitalWrite(PB8, FUN_HIGH); /* pull-up: a missing transceiver reads as an idle bus */
	funDigitalWrite(PB12, FUN_HIGH);
	funPinMode(PB9, GPIO_CFGLR_OUT_50Mhz_AF_PP);
	funPinMode(PB13, GPIO_CFGLR_OUT_50Mhz_AF_PP);

	for (int b = 0; b < 2; b++) {
		bus[b].can->CTLR = (bus[b].can->CTLR & ~(uint32_t)CAN_CTLR_SLEEP) | CAN_CTLR_INRQ;
		wait_inak(bus[b].can, 1);
	}
	/* Filters belong to CAN1 and are shared: banks 0-13 for CAN1, 14-27 for CAN2. One
	 * accept-everything 32-bit mask filter each, into FIFO 0. */
	CAN1->FCTLR = CAN_FCTLR_FINIT | (14u << 8);
	CAN1->FMCFGR = 0;
	CAN1->FSCFGR = (1u << 0) | (1u << 14);
	CAN1->FAFIFOR = 0;
	CAN1->sFilterRegister[0].FR1 = 0;
	CAN1->sFilterRegister[0].FR2 = 0;
	CAN1->sFilterRegister[14].FR1 = 0;
	CAN1->sFilterRegister[14].FR2 = 0;
	CAN1->FWR = (1u << 0) | (1u << 14);
	CAN1->FCTLR &= ~(uint32_t)CAN_FCTLR_FINIT;

	NVIC_EnableIRQ(USB_HP_CAN1_TX_IRQn);
	NVIC_EnableIRQ(USB_LP_CAN1_RX0_IRQn);
	NVIC_EnableIRQ(CAN1_SCE_IRQn);
	NVIC_EnableIRQ(CAN2_TX_IRQn);
	NVIC_EnableIRQ(CAN2_RX0_IRQn);
	NVIC_EnableIRQ(CAN2_SCE_IRQn);
}

/* ---- USB serial ------------------------------------------------------------ */

#define USB_RXQ 1024
#define USB_TXQ 2048
static uint8_t usb_rx[USB_RXQ], usb_tx[USB_TXQ];
static volatile uint16_t urx_head, urx_tail;
static uint16_t utx_head, utx_tail;
static volatile uint8_t usb_dtr_dropped;

int HandleInRequest(struct _USBState *ctx, int endp, uint8_t *data, int len)
{
	(void)ctx; (void)endp; (void)data; (void)len;
	return 0;
}

void HandleDataOut(struct _USBState *ctx, int endp, uint8_t *data, int len)
{
	if (endp == 0) {
		ctx->USBFS_SetupReqLen = 0; /* acknowledge the data stage of SET_LINE_CODING */
		return;
	}
	if (endp != 2) return;
	for (int i = 0; i < len; i++) {
		uint16_t next = (uint16_t)((urx_head + 1) % USB_RXQ);
		if (next == urx_tail) break; /* the PC tool waits for each reply, so this does not fill */
		usb_rx[urx_head] = data[i];
		urx_head = next;
	}
}

int HandleSetupCustom(struct _USBState *ctx, int setup_code)
{
	if (!(ctx->USBFS_SetupReqType & USB_REQ_TYP_CLASS)) return 0;
	switch (setup_code) {
	case CDC_SET_LINE_CTLSTE:
		if (!(ctx->USBFS_IndexValue & 1)) usb_dtr_dropped = 1; /* wValue bit 0 is DTR */
		return ctx->USBFS_SetupReqLen ? ctx->USBFS_SetupReqLen : -1;
	case CDC_SET_LINE_CODING:
	case CDC_SEND_BREAK:
		return ctx->USBFS_SetupReqLen ? ctx->USBFS_SetupReqLen : -1;
	case CDC_GET_LINE_CODING:
		return ctx->USBFS_SetupReqLen;
	}
	return 0;
}

static int h_usb_write(void *ctx, const uint8_t *p, int len)
{
	(void)ctx;
	int room = (utx_tail + USB_TXQ - utx_head - 1) % USB_TXQ;
	if (len > room) return 0;
	for (int i = 0; i < len; i++) {
		usb_tx[utx_head] = p[i];
		utx_head = (uint16_t)((utx_head + 1) % USB_TXQ);
	}
	return 1;
}

static void usb_pump(void)
{
	uint8_t buf[64];
	int n = 0;
	__disable_irq();
	while (urx_tail != urx_head && n < (int)sizeof buf) {
		buf[n++] = usb_rx[urx_tail];
		urx_tail = (uint16_t)((urx_tail + 1) % USB_RXQ);
	}
	__enable_irq();
	if (n) ctr_app_usb_rx(&app, buf, n);

	if (utx_tail != utx_head && !USBFSCTX.endpoints[3].busy) {
		n = 0;
		uint16_t t = utx_tail;
		while (t != utx_head && n < 63) { /* 63: a short packet ends the transfer */
			buf[n++] = usb_tx[t];
			t = (uint16_t)((t + 1) % USB_TXQ);
		}
		if (USBFS_SendEndpointNEW(3, buf, n, 1) == 0) utx_tail = t;
	}
	if (usb_dtr_dropped) { /* the PC closed the port: stop streaming to nobody */
		usb_dtr_dropped = 0;
		app.monitor = 0;
	}
}

/* ---- configuration store ----------------------------------------------------- */

static int h_store_erase(void *ctx)
{
	(void)ctx;
	/* One page per call, so interrupts are only off for one page erase at a time. */
	for (uint32_t a = 0; a < STORE_SIZE; a += CTR_PAGE) {
		if (ch20x_30x_flash_cmd_erase(STORE_ADDR + a, CTR_PAGE)) return -1;
		IWDG->CTLR = 0xAAAA;
	}
	return 0;
}

static int h_store_write(void *ctx, uint32_t off, const uint8_t *page)
{
	(void)ctx;
	static uint32_t aligned[CTR_PAGE / 4];
	if (off % CTR_PAGE || off + CTR_PAGE > STORE_SIZE) return -1;
	memcpy(aligned, page, CTR_PAGE);
	if (ch20x_30x_flash_cmd_write(STORE_ADDR + off, (const uint8_t *)aligned, CTR_PAGE)) return -1;
	return memcmp((const void *)(STORE_ADDR + off), aligned, CTR_PAGE) ? -1 : 0;
}

/* ---- inputs, outputs, LEDs ---------------------------------------------------- */

static int32_t in_mv[CTR_NIN];

static void io_init(void)
{
	static const uint8_t outs[] = {PIN_OUT1, PIN_OUT2};
	static const uint8_t leds[] = {PIN_LED_STATUS, PIN_LED_A, PIN_LED_B};
	for (unsigned i = 0; i < sizeof outs; i++) {
		funDigitalWrite(outs[i], FUN_LOW);
		funPinMode(outs[i], GPIO_CFGLR_OUT_10Mhz_PP);
	}
	for (unsigned i = 0; i < sizeof leds; i++) {
		funDigitalWrite(leds[i], FUN_HIGH); /* LEDs light when the pin is low */
		funPinMode(leds[i], GPIO_CFGLR_OUT_10Mhz_PP);
	}
	funPinMode(PIN_IN1, GPIO_CFGLR_IN_ANALOG);
	funPinMode(PIN_IN2, GPIO_CFGLR_IN_ANALOG);
	funPinMode(PIN_VSENSE, GPIO_CFGLR_IN_ANALOG);
	funAnalogInit();
}

/* One conversion per call, round the three channels. 3.3 V reference, 12 bit. The inputs
 * have a 100 k / 22 k divider (18 V full scale), the supply sense 100 k / 10 k (36 V). */
static void adc_poll(void)
{
	static const uint8_t ch[CTR_NIN] = {ADC_IN1, ADC_IN2, ADC_VSENSE};
	static const uint16_t top[CTR_NIN] = {122, 122, 110}, bottom[CTR_NIN] = {22, 22, 10};
	static uint8_t i;
	int raw = funAnalogRead(ch[i]);
	in_mv[i] = (int32_t)((uint32_t)raw * 3300u * top[i] / (4095u * bottom[i]));
	i = (uint8_t)((i + 1) % CTR_NIN);
}

static void h_set_out(void *ctx, int n, int on)
{
	(void)ctx;
	funDigitalWrite(n ? PIN_OUT2 : PIN_OUT1, on ? FUN_HIGH : FUN_LOW);
}

static int32_t h_get_in(void *ctx, int n) { (void)ctx; return in_mv[n]; }

static void h_reboot(void *ctx)
{
	(void)ctx;
	for (uint32_t t = ms_now; ms_now - t < 50;) usb_pump(); /* let the reply leave */
	NVIC_SystemReset();
}

/* Status LED: on = translating, slow blink = no configuration, fast blink = the stored
 * configuration was refused. Bus LEDs flash on received frames. */
static void leds(uint32_t rx_seen[2])
{
	static uint32_t until[2];
	int st = app.running ? 1 : app.cfg_err ? (ms_now / 100) & 1 : (ms_now / 1000) & 1;
	funDigitalWrite(PIN_LED_STATUS, st ? FUN_LOW : FUN_HIGH);
	for (int b = 0; b < 2; b++) {
		if (bus[b].st.rx != rx_seen[b]) { rx_seen[b] = bus[b].st.rx; until[b] = ms_now + 30; }
		funDigitalWrite(b ? PIN_LED_B : PIN_LED_A, (int32_t)(until[b] - ms_now) > 0 ? FUN_LOW : FUN_HIGH);
	}
}

/* ---- main ----------------------------------------------------------------------- */

int main(void)
{
	SystemInit();
	funGpioInitAll();
	RCC->APB2PCENR |= RCC_APB2Periph_AFIO;
	time_init();
	io_init();
	can_init();
	USBFSSetup();

	/* Independent watchdog, about 1 s: LSI 40 kHz / 64 = 625 Hz, reload 625. */
	IWDG->CTLR = 0x5555;
	IWDG->PSCR = 4;
	IWDG->RLDR = 625;
	IWDG->CTLR = 0xAAAA;
	IWDG->CTLR = 0xCCCC;

	static const ctr_app_hal hal = {
		.store = (const uint8_t *)STORE_ADDR, .store_size = STORE_SIZE,
		.store_erase = h_store_erase, .store_write = h_store_write, .usb_write = h_usb_write,
		.can_config = h_can_config, .can_tx = h_can_tx, .can_stats = h_can_stats,
		.set_out = h_set_out, .get_in = h_get_in, .reboot = h_reboot,
	};
	for (int i = 0; i < 2 * CTR_NIN; i++) adc_poll();
	ctr_app_init(&app, &hal, ms_now);

	uint32_t rx_seen[2] = {0, 0}, last_ms = 0;
	for (;;) {
		IWDG->CTLR = 0xAAAA;

		for (int budget = 32; budget && rx_tail != rx_head; budget--) {
			rx_item it = rxq[rx_tail];
			rx_tail = (uint16_t)((rx_tail + 1) % RXQ);
			ctr_app_can_rx(&app, &it.f, it.ms);
		}
		uint32_t now = ms_now;
		ctr_app_poll(&app, now);
		usb_pump();
		if (now != last_ms) {
			last_ms = now;
			tx_watch(&bus[0]);
			tx_watch(&bus[1]);
			adc_poll();
			leds(rx_seen);
		}
	}
}
