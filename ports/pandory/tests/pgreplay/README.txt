Tests of the Pandory DX picture on a PC. Traces and lists are made from the ROM: never commit them.
  MVC2_GL=null MVC2_TRACE=t.pg MVC2_TRACE_FROM=n     the game under qemu writes its recordings; MVC2_SHOT gives the software pictures
  pgreplay t.pg -o out -s 1400=shot_1400_soft.bmp    plays them with the PC's OpenGL ES 2 and compares (SDL_VIDEO_FORCE_EGL=1)
  MVC2_LISTS=l.bin                                   every 50th frame's lists, for:
  lists l.bin 50 (T=1: times)                        rd_gl1 and the recorder alone, a hash a frame; for ARM, count.c counts instructions
  threads_test.sh l.bin                              the three threads: TSan, ASan, determinism, slow, one CPU, starts and stops, mutants
  PG_WIN=1280x720 MVC2_SCALE=fit scale l.bin out     the frames and a menu at a screen size, as raw RGBA (built as threads.c with -DPG_TEST)
  modes native | modes pg                            144 shading cases (fog, offset, alpha, 16-bit forms) against desktop OpenGL
  pace l.bin frames game build show peak every       the pacing in real time with the device's times (PACE=1, built as threads.c with -DPG_TEST)
