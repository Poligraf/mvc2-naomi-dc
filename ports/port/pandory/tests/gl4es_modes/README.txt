rd_gl1 on the PC through gl4es: one textured quad per shading mode and 16-bit format, read back, native desktop GL
against gl4es on GLES2 (what the Pandory DX's Mali does). Build gl4es for the PC (no X11, no EGL, ES 2):
  git clone https://github.com/ptitSeb/gl4es && cmake -S gl4es -B gl4es/build -G Ninja -DNOX11=ON -DNOEGL=ON -DDEFAULT_ES=2
Compile rd.c rd_gl1.c rd_gl1_tex.c from port/render (64-bit works) with modes.c and SDL2, then:
  ./modes native                                  (desktop GL, the truth)
  W="less pool" SDL_VIDEO_FORCE_EGL=1 ./modes gl4es <gl4es>/lib/libGL.so.1   (W = the rd_gl1 option words)
With "mips" in W every textured draw is black under gl4es; without it the 24 lines equal the native ones.
