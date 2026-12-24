# Non-UI sources of cantr-gui, included by gui/Makefile.
#
#   CG_CORE    basenames of gui/src files (no SDL video, no Nuklear; cg_link uses SDL
#              threads, so link against SDL2)
#   CG_SHARED  C files shared with cantr and the firmware, relative to gui/
#   CG_TESTS   unit and link test programs in gui/tests (name.c)
#   CG_INC     extra include flags, relative to gui/
#
# Build and run the back-end tests (ASan + UBSan) with
#       make -C gui/tests test
# which is what "make test" in gui/ should call. They need sdl2-config, and build
# host/cantr and host/cantr-simdev themselves. On Linux pass -D_DEFAULT_SOURCE.

CG_CORE   = cg_link cg_ports cg_doc cg_mon cg_sim cg_text
CG_SHARED = ../core/ctr_engine.c ../core/ctr_proto.c ../host/ctr_compile.c \
            ../host/ctr_link.c ../host/ctr_simrun.c ../host/serial.c
CG_TESTS  = test_ports test_doc test_mon test_sim test_text test_link
CG_INC    = -Isrc -I../core -I../host
