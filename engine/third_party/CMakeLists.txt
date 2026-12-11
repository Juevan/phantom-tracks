# Third-party code built from pinned git submodules.

# Configure-time text patches of third-party sources: `var` holds a file's text, and each call replaces `from` with
# `to` in it, failing the configure if `from` is gone (the file changed upstream). The patched copy is written to the
# build directory and compiled instead of the original. (The strings contain semicolons, so they are passed quoted and
# never as CMake lists.)
function(ffcc_patch var file from to)
  string(FIND "${${var}}" "${from}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file} changed upstream: cannot apply our patch (looking for: ${from})")
  endif()
  string(REPLACE "${from}" "${to}" patched "${${var}}")
  set(${var} "${patched}" PARENT_SCOPE)
endfunction()

function(ffcc_write_patched var path)
  file(WRITE ${path}.tmp "${${var}}")
  configure_file(${path}.tmp ${path} COPYONLY)  # (rewritten only when it changes)
endfunction()

# ---- melonDS core (GPL-3.0-or-later) ----
# Built from our own source list rather than melonDS's CMake: we need the emulation core and its renderers only
# (no frontend, JIT or GDB stub), and the recompiled ARM9 replaces melonDS's ARM9 interpreter at run time.
# Nix (and other out-of-tree builds) can point at an unpacked copy of the same pinned commit.
set(MELONDS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/melonDS" CACHE PATH "Path to the melonDS source tree (default: the git submodule)")
if(NOT EXISTS ${MELONDS_DIR}/src/NDS.cpp)
  message(FATAL_ERROR "melonDS is missing at ${MELONDS_DIR}: run `git submodule update --init --recursive` or set -DMELONDS_DIR=<path>")
endif()
set(MS ${MELONDS_DIR}/src)

# GPU3D.cpp: hooks that see every GX command the geometry engine executes and every VBlank (for frame interpolation,
# which records each scene's command stream and swaps in a blended polygon list), and a replay mode in which the
# engine can be fed commands without raising GX FIFO interrupts or DMA requests on the console. The runtime declares
# these in runtime/src/gx_hook.hpp.
file(READ ${MS}/GPU3D.cpp gpu3d_src)
string(REPLACE "\r\n" "\n" gpu3d_src "${gpu3d_src}")
ffcc_patch(gpu3d_src GPU3D.cpp "using Platform::LogLevel;\n"
  "using Platform::LogLevel;\n\n// ffcc patch\nint FfccWideExtra = 0;\nint FfccHudEdges = 0, FfccHudScale = 100;\nextern \"C\" int ffcc_wide_scene = 0; // set by the game while a scene uses the widened projection, counts down per VBlank\nextern \"C\" int ffcc_wide_block = 0;  // frames left in which the scene stays 4:3 (only orthographic geometry: the title)\nstatic int ffcc_ortho_verts = 0, ffcc_persp_verts = 0;\n#define FFCC_WIDE_ACTIVE (ffcc_wide_scene > 0 && ffcc_wide_block == 0)\nvoid (*FfccGxCommandHook)(void* context, u8 command, u32 param) = nullptr;\nvoid (*FfccGxVBlankHook)(void* context, bool flushed) = nullptr;\nvoid* FfccGxCommandHookContext = nullptr;\nbool FfccGxReplaying = false;\n")
ffcc_patch(gpu3d_src GPU3D.cpp "CmdFIFOEntry entry = CmdFIFORead();\n"
  "CmdFIFOEntry entry = CmdFIFORead();\n    if (FfccGxCommandHook && !FfccGxReplaying) FfccGxCommandHook(FfccGxCommandHookContext, entry.Command, entry.Param); // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::CheckFIFOIRQ() noexcept\n{\n"
  "void GPU3D::CheckFIFOIRQ() noexcept\n{\n    if (FfccGxReplaying) return; // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::CheckFIFODMA() noexcept\n{\n"
  "void GPU3D::CheckFIFODMA() noexcept\n{\n    if (FfccGxReplaying) return; // ffcc patch\n")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::VBlank() noexcept\n{\n"
  "void GPU3D::VBlank() noexcept\n{\n    const bool ffcc_flushed = GeometryEnabled && RenderingEnabled && FlushRequest; // ffcc patch\n    if (!FfccGxReplaying) // ffcc patch: a replayed scene (interpolation, runtime/src/gx_stream.cpp) is not a new scene\n    {\n    if (ffcc_wide_scene > 0 && ffcc_flushed) ffcc_wide_scene--; // ffcc patch: counts scenes, not VBlanks, so a stall (a load) does not end it\n    if (ffcc_ortho_verts > 16 && ffcc_persp_verts == 0) ffcc_wide_block = 30; else if (ffcc_wide_block > 0) ffcc_wide_block--;\n    ffcc_ortho_verts = ffcc_persp_verts = 0;\n    }\n    if (FfccWideExtra && FfccWideFollowScene && Viewport[1] == 191 && Viewport[3] == 0 && Viewport[2] - Viewport[0] == 255 && Viewport[0] <= 128) // ffcc patch: a full-screen viewport set once per scene (Spirit Tracks) or restored by a save state follows the scene, each frame (FfccWideFollowScene: the game asks for it)\n    {\n        if (FFCC_WIDE_ACTIVE) { Viewport[0] = 0; Viewport[2] = 255; Viewport[4] = 256 + 2 * FfccWideExtra; }\n        else { Viewport[0] = FfccWideExtra; Viewport[2] = 255 + FfccWideExtra; Viewport[4] = 256; }\n    }\n")
ffcc_patch(gpu3d_src GPU3D.cpp "            FlushRequest = 0;\n        }\n    }\n}\n"
  "            FlushRequest = 0;\n        }\n    }\n    if (FfccGxVBlankHook && !FfccGxReplaying) FfccGxVBlankHook(FfccGxCommandHookContext, ffcc_flushed); // ffcc patch\n}\n")
ffcc_patch(gpu3d_src GPU3D.cpp "            Viewport[4] = (Viewport[2] - Viewport[0] + 1) & 0x1FF;          // width\n"
  "            Viewport[4] = (Viewport[2] - Viewport[0] + 1) & 0x1FF;          // width\n            if (FfccWideExtra && Viewport[2] >= Viewport[0]) // ffcc patch: a widened scene fills the wide texture, any other (the title or an inset viewport) sits in its middle\n            {\n                if (FFCC_WIDE_ACTIVE && Viewport[0] <= 16 && Viewport[2] >= 240)\n                {\n                    Viewport[0] = 0; Viewport[2] = 255; Viewport[4] = 256 + 2 * FfccWideExtra;\n                }\n                else\n                {\n                    Viewport[0] += FfccWideExtra; Viewport[2] += FfccWideExtra;\n                }\n            }\n")
# An orthographic projection (no z in w) is not widened by the game: squeeze it back to 4:3 in the wide viewport, so it
# keeps its proportions. A frame with ortho geometry and no perspective at all (the title) stays 4:3 altogether, for
# a while (ffcc_wide_block), instead of widening a backdrop that has nothing for the sides.
ffcc_patch(gpu3d_src GPU3D.cpp "    vertextrans->Position[3] = (vertex[0]*ClipMatrix[3] + vertex[1]*ClipMatrix[7] + vertex[2]*ClipMatrix[11] + vertex[3]*ClipMatrix[15]) >> 12;\n"
  "    vertextrans->Position[3] = (vertex[0]*ClipMatrix[3] + vertex[1]*ClipMatrix[7] + vertex[2]*ClipMatrix[11] + vertex[3]*ClipMatrix[15]) >> 12;\n    if (FfccWideExtra && ProjMatrix[11] == 0 && ProjMatrix[15] == 0x1000) // ffcc patch\n    {\n        if (!FfccGxReplaying) ffcc_ortho_verts++;\n        if (FFCC_WIDE_ACTIVE) vertextrans->Position[0] = (vertextrans->Position[0] * 256) / (256 + 2 * FfccWideExtra);\n    }\n    else if (!FfccGxReplaying) ffcc_persp_verts++;\n")
# The vertices' X positions wrap at 9 bits (13 for the hi-res ones): a picture wider than 511 pixels needs more.
ffcc_patch(gpu3d_src GPU3D.cpp "vtx->FinalPosition[0] = posX & 0x1FF;"
  "vtx->FinalPosition[0] = posX & (FfccWideExtra ? 0x7FF : 0x1FF); // ffcc patch")
ffcc_patch(gpu3d_src GPU3D.cpp "vtx->HiresPosition[0] = posX & 0x1FFF;"
  "vtx->HiresPosition[0] = posX & (FfccWideExtra ? 0x7FFF : 0x1FFF); // ffcc patch")
# Stable texture mapping: quads whose texture coordinates no perspective transform can fit are cut into a grid (the code
# is in ffcc_stable_uv.inc, which is spliced into the start of SubmitPolygon).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_stable_uv.inc)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_stable_uv.inc ffcc_stable_uv_body)
string(REPLACE "\r\n" "\n" ffcc_stable_uv_body "${ffcc_stable_uv_body}")
ffcc_patch(gpu3d_src GPU3D.cpp "void GPU3D::SubmitPolygon() noexcept\n{\n"
  "void GPU3D::SubmitPolygon() noexcept\n{\n${ffcc_stable_uv_body}")
ffcc_patch(gpu3d_src GPU3D.cpp "#include <algorithm>\n"
  "#include <algorithm>\n#include <cmath>\n")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\nint FfccStableUV = 0; // ffcc patch\nint FfccSmoothTex = 0; // ffcc patch\nstatic bool ffcc_subdividing = false;\nstatic int ffcc_added_p = 0, ffcc_added_v = 0, ffcc_replay_added_p = 0, ffcc_replay_added_v = 0, ffcc_base_p = 0, ffcc_base_v = 0, ffcc_last_p = 0, ffcc_last_v = 0;\n#define FFCC_UV_GRID 4\n")
# Two-screen 3D shown joined (the frontend sets ffcc_join_screens: Spirit Tracks): the game splits one tall view between
# the screens, the top one's projection shifted up by 2.19 screen heights (_21 = 8960) for the DS's gap between them.
# Shown one above the other that gap was a seam; shifted by exactly 2 (8192) the two halves meet.
ffcc_patch(gpu3d_src GPU3D.cpp "                        MatrixLoad4x4(ProjMatrix, (s32*)ExecParams);\n"
  "                        MatrixLoad4x4(ProjMatrix, (s32*)ExecParams);\n                        if (ffcc_join_screens && ProjMatrix[9] > 8192 && ProjMatrix[9] < 12288) ProjMatrix[9] = 8192; // ffcc patch (ffcc_join_screens)\n                        else if (ffcc_join_screens && ProjMatrix[9] < -8192 && ProjMatrix[9] > -12288) ProjMatrix[9] = -8192;\n")
ffcc_patch(gpu3d_src GPU3D.cpp "bool FfccGxReplaying = false;\n"
  "bool FfccGxReplaying = false;\nextern \"C\" int ffcc_join_screens = 0; // the two screens are shown joined (frontend: Spirit Tracks)\nint FfccWideFollowScene = 0; // the full-screen viewport follows the scene each frame (VBlank; the game sets it: Spirit Tracks)\n")
ffcc_write_patched(gpu3d_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D.cpp)

# GPU3D_OpenGL.cpp: with FfccWideExtra set, the 3D texture is (256 + 2 * extra) pixels wide (a widescreen picture; the
# geometry engine's viewport and the game's projection are widened to match, a game hook sets them).
file(READ ${MS}/GPU3D_OpenGL.cpp gpu3d_gl_src)
string(REPLACE "\r\n" "\n" gpu3d_gl_src "${gpu3d_gl_src}")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    if (betterpolygons == BetterPolygons && scale == ScaleFactor)\n        return;\n"
  "    if (betterpolygons == BetterPolygons && scale == ScaleFactor && ScreenW == (256 + 2 * FfccWideExtra) * scale) // ffcc patch\n        return;\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    ScreenW = 256 * scale;\n"
  "    ScreenW = (256 + 2 * FfccWideExtra) * scale; // ffcc patch\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "namespace melonDS
{
" "namespace melonDS
{
extern int FfccWideExtra; // ffcc patch
extern int FfccSmoothTex; // ffcc patch
")
# Texture smoothing: the setting goes to the 3D shader as the uSmoothTex uniform, cached per shader program.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    if (CurShaderID == flags) return;
    glUseProgram(RenderShader[flags]);
    CurShaderID = flags;

    RenderModeULoc = glGetUniformLocation(RenderShader[flags], \"uRenderMode\");
"
"    static GLuint ffcc_smooth_prog[2] = {};
    static GLint ffcc_smooth_loc[2] = {};
    static int ffcc_smooth_val[2] = {};
    if (CurShaderID != flags)
    {
        glUseProgram(RenderShader[flags]);
        CurShaderID = flags;

        RenderModeULoc = glGetUniformLocation(RenderShader[flags], \"uRenderMode\");
    }
    const GLuint prog = RenderShader[flags];
    if (ffcc_smooth_prog[flags] != prog)
    {
        ffcc_smooth_prog[flags] = prog;
        ffcc_smooth_loc[flags] = glGetUniformLocation(prog, \"uSmoothTex\");
        ffcc_smooth_val[flags] = -1;
    }
    if (ffcc_smooth_loc[flags] >= 0 && ffcc_smooth_val[flags] != FfccSmoothTex)
    {
        ffcc_smooth_val[flags] = FfccSmoothTex;
        glUniform1i(ffcc_smooth_loc[flags], FfccSmoothTex);
    } // ffcc patch
")
# The 3D textures' wrap modes through sampler objects (ph patch: smeared textures on a phone's GPU, see the code).
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "void GLRenderer3D::SetupPolygonTexture(const RendererPolygon* poly) const\n{\n"
  "// ph patch: the 3D's textures repeat, mirror or clamp through a sampler object per mode, bound for each draw, instead\n// of changing the texture's own wrap state between draws: a phone's GPU driver (Mali, which draws a frame's draws later\n// in one go) applied a later wrap state to earlier draws, and textures that repeat smeared as if clamped.\nstatic GLuint ph_wrap_samplers[9] = {};\nstatic GLuint ph_bound_samplers[3] = {};\nstatic void ph_bind_wrap_sampler(GLuint unit, GLint s, GLint t)\n{\n    if (!ph_wrap_samplers[0])\n    {\n        const GLint modes[3] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};\n        glGenSamplers(9, ph_wrap_samplers);\n        for (int k = 0; k < 9; k++)\n        {\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_WRAP_S, modes[k / 3]);\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_WRAP_T, modes[k % 3]);\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_MIN_FILTER, GL_NEAREST);\n            glSamplerParameteri(ph_wrap_samplers[k], GL_TEXTURE_MAG_FILTER, GL_NEAREST);\n        }\n    }\n    const int si = s == GL_CLAMP_TO_EDGE ? 0 : s == GL_REPEAT ? 1 : 2;\n    const int ti = t == GL_CLAMP_TO_EDGE ? 0 : t == GL_REPEAT ? 1 : 2;\n    const GLuint samp = ph_wrap_samplers[si * 3 + ti];\n    if (ph_bound_samplers[unit] != samp)\n    {\n        ph_bound_samplers[unit] = samp;\n        glBindSampler(unit, samp);\n    }\n}\n// After RenderSceneChunk passes: the other passes read these texture units with their textures' own state.\nstatic void ph_unbind_wrap_samplers()\n{\n    for (GLuint unit = 0; unit < 3; unit++)\n    {\n        if (ph_bound_samplers[unit])\n        {\n            ph_bound_samplers[unit] = 0;\n            glBindSampler(unit, 0);\n        }\n    }\n}\n\nvoid GLRenderer3D::SetupPolygonTexture(const RendererPolygon* poly) const\n{\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, repeatS);\n    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, repeatT);\n}\n"
  "    ph_bind_wrap_sampler(iscap ? (poly->TexID == (GLuint)-1 ? 1 : 2) : 0, repeatS, repeatT); // ph patch\n}\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    for (int i = 0; i < NumFinalPolys; )\n    {\n        RendererPolygon* rp = &PolygonList[i];\n\n        if (rp->PolyData->IsShadowMask) { i++; continue; }\n        if (rp->PolyData->Translucent) { i++; continue; }\n\n        if (rp->PolyData->Attr & (1<<14))\n            glDepthFunc(GL_LEQUAL);\n        else\n            glDepthFunc(GL_LESS);\n\n        u32 polyattr = rp->PolyData->Attr;\n        u32 polyid = (polyattr >> 24) & 0x3F;\n\n        glStencilFunc(GL_ALWAYS, polyid, 0xFF);\n        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);\n        glStencilMask(0xFF);\n\n        i += RenderPolygonBatch(i);\n    }\n"
  "    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); // ffcc patch: invariant in Pass 1\n    glStencilMask(0xFF);\n    GLenum ffcc_pass1_depth = GL_LESS;\n    u32 ffcc_pass1_polyid = 0xFFFFFFFFu;\n    for (int i = 0; i < NumFinalPolys; )\n    {\n        RendererPolygon* rp = &PolygonList[i];\n\n        if (rp->PolyData->IsShadowMask) { i++; continue; }\n        if (rp->PolyData->Translucent) { i++; continue; }\n\n        const GLenum df = (rp->PolyData->Attr & (1<<14)) ? GL_LEQUAL : GL_LESS;\n        if (df != ffcc_pass1_depth)\n        {\n            ffcc_pass1_depth = df;\n            glDepthFunc(df);\n        }\n\n        u32 polyattr = rp->PolyData->Attr;\n        u32 polyid = (polyattr >> 24) & 0x3F;\n        if (polyid != ffcc_pass1_polyid)\n        {\n            ffcc_pass1_polyid = polyid;\n            glStencilFunc(GL_ALWAYS, polyid, 0xFF);\n        }\n\n        i += RenderPolygonBatch(i);\n    }\n")
# Pass 3 (translucent/shadow polygons): cache GL state and uniform across batches (Mesa nvc0 validates CSOs on each state
# change), and clear stencil shadow bit 0x80 once per contiguous IsShadowMask run.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        // pass 3: translucent pixels\n\n        for (int i = 0; i < NumFinalPolys; )\n        {\n            RendererPolygon* rp = &PolygonList[i];\n\n            if (rp->PolyData->IsShadowMask)\n            {\n                // clear shadow bits in stencil buffer\n\n                glStencilMask(0x80);\n                glClear(GL_STENCIL_BUFFER_BIT);\n\n                // draw actual shadow mask\n\n                glUniform1i(RenderModeULoc, RenderMode_ShadowMask);\n\n                glDisable(GL_BLEND);\n                glColorMaski(0, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);\n                glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);\n                glDepthMask(GL_FALSE);\n\n                // set stencil bit7 where the shadowmask z-fails\n                glDepthFunc(GL_LESS);\n                glStencilFunc(GL_ALWAYS, 0x80, 0x80);\n                glStencilOp(GL_KEEP, GL_REPLACE, GL_KEEP);\n\n                i += RenderPolygonBatch(i);\n            }\n            else if (rp->PolyData->Translucent)\n            {\n                bool needopaque = ((rp->PolyData->Attr & 0x001F0000) == 0x001F0000);\n\n                u32 polyattr = rp->PolyData->Attr;\n                u32 polyid = (polyattr >> 24) & 0x3F;\n\n                if (polyattr & (1<<14))\n                    glDepthFunc(GL_LEQUAL);\n                else\n                    glDepthFunc(GL_LESS);\n\n                if (needopaque)\n                {\n                    glUniform1i(RenderModeULoc, RenderMode_Opaque);\n\n                    glDisable(GL_BLEND);\n                    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);\n                    glColorMaski(1, GL_TRUE, GL_TRUE, fogenable, GL_FALSE);\n\n                    // set stencil to polyID\n                    glStencilFunc(GL_ALWAYS, polyid, 0xFF);\n                    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);\n                    glStencilMask(0xFF);\n\n                    glDepthMask(GL_TRUE);\n\n                    RenderSinglePolygon(i);\n                }\n\n                glUniform1i(RenderModeULoc, RenderMode_Translucent);\n\n                GLboolean transfog;\n                if (!(polyattr & (1<<15))) transfog = fogenable;\n                else                       transfog = GL_FALSE;\n\n                if (rp->PolyData->IsShadow)\n                {\n                    glDisable(GL_BLEND);\n                    glColorMaski(0, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);\n                    glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);\n                    glDepthMask(GL_FALSE);\n\n                    // render where polyID matches (ignoring other bits)\n                    // clear bit7 where it passes\n                    glStencilFunc(GL_EQUAL, polyid, 0x3F);\n                    glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);\n                    glStencilMask(0x80);\n\n                    RenderSinglePolygon(i);\n\n                    glEnable(GL_BLEND);\n                    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);\n                    glColorMaski(1, GL_FALSE, GL_FALSE, transfog, GL_FALSE);\n\n                    // render where bit7 is set (ie. shadow mask)\n                    // set bit6 and replace polyID\n                    glStencilFunc(GL_EQUAL, 0xC0|polyid, 0x80);\n                    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);\n                    glStencilMask(0x7F);\n\n                    if (polyattr & (1<<11)) glDepthMask(GL_TRUE);\n                    else                    glDepthMask(GL_FALSE);\n\n                    i += RenderSinglePolygon(i);\n                }\n                else\n                {\n                    glEnable(GL_BLEND);\n                    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);\n                    glColorMaski(1, GL_FALSE, GL_FALSE, transfog, GL_FALSE);\n\n                    // render where polyID and bit6 do not match\n                    // set bit6 and set polyID\n                    glStencilFunc(GL_NOTEQUAL, 0x40|polyid, 0x7F);\n                    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);\n                    glStencilMask(0x7F);\n\n                    if (polyattr & (1<<11)) glDepthMask(GL_TRUE);\n                    else                    glDepthMask(GL_FALSE);\n\n                    i += needopaque ? RenderSinglePolygon(i) : RenderPolygonBatch(i);\n                }\n            }\n            else\n                i++;\n        }\n"
  "        // pass 3: translucent pixels (ffcc patch: cache GL state across batches)\n        int p3_mode = -1, p3_shader = CurShaderID, p3_blend = -1, p3_cm0 = -1, p3_cm1 = -1, p3_dmask = -1;\n        GLenum p3_depth = 0, p3_dpfail = 0, p3_dppass = 0, p3_sfunc = 0;\n        GLint p3_sref = -1;\n        GLuint p3_sfunmask = 0xFFFFFFFFu, p3_smask = 0xFFFFFFFFu;\n        bool p3_mask_open = false;\n        auto p3_set_mode = [&](int m) { if (p3_shader != CurShaderID || p3_mode != m) { p3_shader = CurShaderID; p3_mode = m; glUniform1i(RenderModeULoc, m); } };\n        auto p3_set_depth = [&](GLenum f) { if (p3_depth != f) { p3_depth = f; glDepthFunc(f); } };\n        auto p3_set_blend = [&](bool en) { int v = en ? 1 : 0; if (p3_blend != v) { p3_blend = v; if (en) glEnable(GL_BLEND); else glDisable(GL_BLEND); } };\n        auto p3_set_cm0 = [&](bool en) { int v = en ? 1 : 0; if (p3_cm0 != v) { p3_cm0 = v; GLboolean g = en ? GL_TRUE : GL_FALSE; glColorMaski(0, g, g, g, g); } };\n        auto p3_set_cm1 = [&](bool rg, GLboolean b) { int k = (rg ? 2 : 0) | (b ? 1 : 0); if (p3_cm1 != k) { p3_cm1 = k; GLboolean grg = rg ? GL_TRUE : GL_FALSE; glColorMaski(1, grg, grg, b ? GL_TRUE : GL_FALSE, GL_FALSE); } };\n        auto p3_set_dmask = [&](bool en) { int v = en ? 1 : 0; if (p3_dmask != v) { p3_dmask = v; glDepthMask(en ? GL_TRUE : GL_FALSE); } };\n        auto p3_set_smask = [&](GLuint m) { if (p3_smask != m) { p3_smask = m; glStencilMask(m); } };\n        auto p3_set_sfunc = [&](GLenum f, GLint r, GLuint m) { if (p3_sfunc != f || p3_sref != r || p3_sfunmask != m) { p3_sfunc = f; p3_sref = r; p3_sfunmask = m; glStencilFunc(f, r, m); } };\n        auto p3_set_sop = [&](GLenum dpfail, GLenum dppass) { if (p3_dpfail != dpfail || p3_dppass != dppass) { p3_dpfail = dpfail; p3_dppass = dppass; glStencilOp(GL_KEEP, dpfail, dppass); } };\n\n        for (int i = 0; i < NumFinalPolys; )\n        {\n            RendererPolygon* rp = &PolygonList[i];\n\n            if (rp->PolyData->IsShadowMask)\n            {\n                // clear shadow bits in stencil buffer once per contiguous shadow-mask run\n                p3_set_smask(0x80);\n                if (!p3_mask_open) { glClear(GL_STENCIL_BUFFER_BIT); p3_mask_open = true; }\n\n                // draw actual shadow mask\n                p3_set_mode(RenderMode_ShadowMask);\n                p3_set_blend(false);\n                p3_set_cm0(false);\n                p3_set_cm1(false, GL_FALSE);\n                p3_set_dmask(false);\n\n                // set stencil bit7 where the shadowmask z-fails\n                p3_set_depth(GL_LESS);\n                p3_set_sfunc(GL_ALWAYS, 0x80, 0x80);\n                p3_set_sop(GL_REPLACE, GL_KEEP);\n\n                i += RenderPolygonBatch(i);\n            }\n            else if (rp->PolyData->Translucent)\n            {\n                p3_mask_open = false;\n                bool needopaque = ((rp->PolyData->Attr & 0x001F0000) == 0x001F0000);\n\n                u32 polyattr = rp->PolyData->Attr;\n                u32 polyid = (polyattr >> 24) & 0x3F;\n\n                p3_set_depth((polyattr & (1<<14)) ? GL_LEQUAL : GL_LESS);\n\n                if (needopaque)\n                {\n                    p3_set_mode(RenderMode_Opaque);\n                    p3_set_blend(false);\n                    p3_set_cm0(true);\n                    p3_set_cm1(true, fogenable);\n\n                    // set stencil to polyID\n                    p3_set_sfunc(GL_ALWAYS, (GLint)polyid, 0xFF);\n                    p3_set_sop(GL_KEEP, GL_REPLACE);\n                    p3_set_smask(0xFF);\n                    p3_set_dmask(true);\n\n                    RenderSinglePolygon(i);\n                }\n\n                p3_set_mode(RenderMode_Translucent);\n\n                GLboolean transfog;\n                if (!(polyattr & (1<<15))) transfog = fogenable;\n                else                       transfog = GL_FALSE;\n\n                if (rp->PolyData->IsShadow)\n                {\n                    p3_set_blend(false);\n                    p3_set_cm0(false);\n                    p3_set_cm1(false, GL_FALSE);\n                    p3_set_dmask(false);\n\n                    // render where polyID matches (ignoring other bits)\n                    // clear bit7 where it passes\n                    p3_set_sfunc(GL_EQUAL, (GLint)polyid, 0x3F);\n                    p3_set_sop(GL_KEEP, GL_ZERO);\n                    p3_set_smask(0x80);\n\n                    RenderSinglePolygon(i);\n\n                    p3_set_blend(true);\n                    p3_set_cm0(true);\n                    p3_set_cm1(false, transfog);\n\n                    // render where bit7 is set (ie. shadow mask)\n                    // set bit6 and replace polyID\n                    p3_set_sfunc(GL_EQUAL, (GLint)(0xC0|polyid), 0x80);\n                    p3_set_sop(GL_KEEP, GL_REPLACE);\n                    p3_set_smask(0x7F);\n                    p3_set_dmask((polyattr & (1<<11)) != 0);\n\n                    i += RenderSinglePolygon(i);\n                }\n                else\n                {\n                    p3_set_blend(true);\n                    p3_set_cm0(true);\n                    p3_set_cm1(false, transfog);\n\n                    // render where polyID and bit6 do not match\n                    // set bit6 and set polyID\n                    p3_set_sfunc(GL_NOTEQUAL, (GLint)(0x40|polyid), 0x7F);\n                    p3_set_sop(GL_KEEP, GL_REPLACE);\n                    p3_set_smask(0x7F);\n                    p3_set_dmask((polyattr & (1<<11)) != 0);\n\n                    i += needopaque ? RenderSinglePolygon(i) : RenderPolygonBatch(i);\n                }\n            }\n            else\n                i++;\n        }\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    if (GPU3D.RenderDispCnt & 0x00A0) // fog/edge enabled\n"
  "    ph_unbind_wrap_samplers(); // ffcc patch: unbind once after Pass 1/2/3\n    if (GPU3D.RenderDispCnt & 0x00A0) // fog/edge enabled\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "    glBindBuffer(GL_UNIFORM_BUFFER, ShaderConfigUBO);\n    void* unibuf = glMapBuffer(GL_UNIFORM_BUFFER, GL_WRITE_ONLY);\n    if (unibuf) memcpy(unibuf, &ShaderConfig, sizeof(ShaderConfig));\n    glUnmapBuffer(GL_UNIFORM_BUFFER);\n"
  "    glBindBuffer(GL_UNIFORM_BUFFER, ShaderConfigUBO);\n    glBufferData(GL_UNIFORM_BUFFER, sizeof(ShaderConfig), &ShaderConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n")
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "        glBindBuffer(GL_ARRAY_BUFFER, VertexBufferID);\n        glBufferSubData(GL_ARRAY_BUFFER, 0, NumVertices*7*4, VertexBuffer);\n\n        // bind to access the index buffer\n        glBindVertexArray(VertexArrayID);\n        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, NumIndices * 2, IndexBuffer);\n        glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, EdgeIndicesOffset * 2, NumEdgeIndices * 2, IndexBuffer + EdgeIndicesOffset);\n"
  "        glBindBuffer(GL_ARRAY_BUFFER, VertexBufferID);\n        glBufferData(GL_ARRAY_BUFFER, NumVertices*7*4, VertexBuffer, GL_STREAM_DRAW); // ffcc patch: orphan VBO\n\n        // bind to access the index buffer\n        glBindVertexArray(VertexArrayID);\n        if (!NumEdgeIndices) // ffcc patch: upload exact IBO directly unless split edge indices exist\n        {\n            glBufferData(GL_ELEMENT_ARRAY_BUFFER, NumIndices * 2, NumIndices ? IndexBuffer : nullptr, GL_STREAM_DRAW);\n        }\n        else\n        {\n            glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(IndexBuffer), nullptr, GL_STREAM_DRAW); // ffcc patch: orphan IBO\n            if (NumIndices)\n                glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, NumIndices * 2, IndexBuffer);\n            glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, EdgeIndicesOffset * 2, NumEdgeIndices * 2, IndexBuffer + EdgeIndicesOffset);\n        }\n")
# BetterPolygons (3D fixes: Seams): convert signed UVs through s32 before u16 so negative floats wrap on ARM64 instead of clamping to 0.
ffcc_patch(gpu3d_gl_src GPU3D_OpenGL.cpp "                *vptr++ = (u16)cS | ((u16)cT << 16);\n"
  "                *vptr++ = (u16)(s32)cS | ((u16)(s32)cT << 16); // switch patch\n")
ffcc_write_patched(gpu3d_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_OpenGL.cpp)

# GPU_OpenGL.cpp: with FfccWideExtra set, the final output (both screens' layers) is (256 + 2 * extra) pixels wide: engine
# A's picture fills it, and engine B's and the display modes' 256-wide pictures sit in the middle (FinalPassFS.glsl).
file(READ ${MS}/GPU_OpenGL.cpp gpu_gl_src)
string(REPLACE "\r\n" "\n" gpu_gl_src "${gpu_gl_src}")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "void GLRenderer::SetScaleFactor(int scale)\n{\n    if (scale == ScaleFactor)\n        return;\n"
  "void GLRenderer::SetScaleFactor(int scale)\n{\n    if (scale == ScaleFactor && ScreenW == (256 + 2 * FfccWideExtra) * scale) // ffcc patch\n        return;\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    ScaleFactor = scale;\n    ScreenW = 256 * scale;\n    ScreenH = 192 * scale;\n\n    const GLenum fbassign2[]"
  "    ScaleFactor = scale;\n    ScreenW = (256 + 2 * FfccWideExtra) * scale; // ffcc patch\n    ScreenH = 192 * scale;\n\n    const GLenum fbassign2[]")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "        glUseProgram(FPShader);\n\n        FinalPassConfig.uScaleFactor = ScaleFactor;\n"
  "        glUseProgram(FPShader);\n        { static GLuint fp_prog = 0; static GLint fp_uextra = -1; if (fp_prog != FPShader) { fp_prog = FPShader; fp_uextra = glGetUniformLocation(FPShader, \"uExtra\"); } if (fp_uextra >= 0) glUniform1i(fp_uextra, FfccWideExtra); } // ffcc patch\n\n        FinalPassConfig.uScaleFactor = ScaleFactor;\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    glUseProgram(CaptureShader);\n\n    GLuint inputA;\n"
  "    glUseProgram(CaptureShader);\n    { static GLuint cap_prog = 0; static GLint cap_uextra = -1, cap_uinputw = -1; if (cap_prog != CaptureShader) { cap_prog = CaptureShader; cap_uextra = glGetUniformLocation(CaptureShader, \"uExtra\"); cap_uinputw = glGetUniformLocation(CaptureShader, \"uInputAWidth\"); } if (cap_uextra >= 0) glUniform1i(cap_uextra, FfccWideExtra); if (cap_uinputw >= 0) glUniform1i(cap_uinputw, (srcA && FfccComputeOutputWidth > 0) ? FfccComputeOutputWidth : (256 + 2 * FfccWideExtra)); } // ffcc + ph + switch patch\n\n    GLuint inputA;\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(FinalPassConfig), &FinalPassConfig);\n"
  "    glBufferData(GL_UNIFORM_BUFFER, sizeof(FinalPassConfig), &FinalPassConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(CaptureConfig), &CaptureConfig);\n"
  "    glBufferData(GL_UNIFORM_BUFFER, sizeof(CaptureConfig), &CaptureConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    glBufferSubData(GL_ARRAY_BUFFER, 0, numvtx * 4 * sizeof(u16), vtxbuf);\n"
  "    glBufferData(GL_ARRAY_BUFFER, numvtx * 4 * sizeof(u16), vtxbuf, GL_STREAM_DRAW); // ffcc patch: orphan VBO\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\nextern int FfccWideExtra; // ffcc patch\n")
# The screens the frame was drawn with (POWCNT1 bit 15 at its last line), for the runtime: a game that moves engine A
# between the screens every frame (Spirit Tracks' two-screen 3D) changes it again in its VBlank handler, before the
# frame is handed over, so GPU.ScreenSwap then is the next frame's.
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "    FinalPassConfig.uScreenSwap[line] = GPU.ScreenSwap;\n"
  "    FinalPassConfig.uScreenSwap[line] = GPU.ScreenSwap;\n    if (line == 191) FfccDrawnScreenSwap = GPU.ScreenSwap; // ffcc patch\n")
ffcc_patch(gpu_gl_src GPU_OpenGL.cpp "extern int FfccWideExtra; // ffcc patch\n"
  "extern int FfccWideExtra; // ffcc patch\nextern int FfccComputeOutputWidth; // ph patch\nint FfccDrawnScreenSwap = -1; // ffcc patch: GPU.ScreenSwap at the frame's last line (-1: none yet)\n")
ffcc_write_patched(gpu_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU_OpenGL.cpp)

# GPU2D_OpenGL.cpp: the compositor reads the 3D layer's middle 256 pixels when that texture is wider.
file(READ ${MS}/GPU2D_OpenGL.cpp gpu2d_gl_src)
string(REPLACE "\r\n" "\n" gpu2d_gl_src "${gpu2d_gl_src}")
# melonDS bug (still in its master): CheckRange takes a bit count, not an end bit. With extended palette slot 32 or
# more it read past the 64-bit bgExtPalDirty, so on the llvm-mingw build (where that memory is not zero) every
# scanline re-rendered the layer: the GPU renderers ran about 2.4x slower (Phantom Hourglass Recomp issue #27, found
# and measured by Vizpok; output unchanged).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            if (bgExtPalDirty.CheckRange(pal, pal + 16))\n"
  "            if (bgExtPalDirty.CheckRange(pal, 16)) // ffcc patch: a bit count (issue #27)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        cfg.BGOffset[0][0] = xpos - ((xpos & 0x100) << 1);\n"
  "        cfg.BGOffset[0][0] = xpos - ((xpos & 0x100) << 1) + FfccWideExtra; // ffcc patch\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            cfg.Size[0] = 256; cfg.Size[1] = 192;\n            cfg.Type = 6;\n"
  "            cfg.Size[0] = FfccComputeOutputWidth > 0 ? FfccComputeOutputWidth : 256 + 2 * FfccWideExtra; cfg.Size[1] = 192; // ph patch: sample the padded Compute texture at its real width\n            cfg.Type = 6;\n")
# Engine A's 2D (its sprite layer, composite and output) is (256 + 2 * extra) pixels wide: the DS's 256 are in the
# middle, backgrounds stay there, sprites can reach the sides, and the 3D layer fills it (see the shaders below).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\nextern int FfccWideExtra, FfccHudEdges, FfccHudScale; // ffcc patch\nextern int FfccComputeOutputWidth; // ph patch\n// The HUD's pickup text (a line of the engine A background layer 2 beside the HUD's item icon) follows the HUD: the\n// rectangle (x0, y0, x1, y1) of DS pixels is moved like the HUD cluster is (anchor.xy, x offset, scale), 0 if none.\nstatic float ffcc_text_hud[4] = {0, 192, 0, 1}, ffcc_text_rect[4] = {0, 0, 0, 0}, ffcc_text_none[4] = {0, 0, 0, 0};\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "void GLRenderer2D::SetScaleFactor(int scale)\n{\n    if (scale == ScaleFactor)\n        return;\n\n    ScaleFactor = scale;\n    ScreenW = 256 * scale;\n"
  "void GLRenderer2D::SetScaleFactor(int scale)\n{\n    const int extra = (GPU2D.Num == 0) ? FfccWideExtra : 0; // ffcc patch\n    if (scale == ScaleFactor && ScreenW == (256 + 2 * extra) * scale)\n        return;\n\n    ScaleFactor = scale;\n    ScreenW = (256 + 2 * extra) * scale;\n")
# (engine B shares engine A's compositor and sprite programs, so the extra width is set per draw, from this renderer's)
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glUseProgram(SpriteShader);\n\n    glDisable(GL_DEPTH_TEST);\n"
  "    glUseProgram(SpriteShader);\n    { static GLuint sp_prog = 0; static GLint sp_uextra = -1; if (sp_prog != SpriteShader) { sp_prog = SpriteShader; sp_uextra = glGetUniformLocation(SpriteShader, \"uExtra\"); } if (sp_uextra >= 0) glUniform1i(sp_uextra, (ScreenW / ScaleFactor - 256) / 2); } // ffcc patch\n\n    glDisable(GL_DEPTH_TEST);\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glUseProgram(CompositorShader);\n\n    glBindBufferBase(GL_UNIFORM_BUFFER, 20, LayerConfigUBO);\n"
  "    glUseProgram(CompositorShader);\n    { static GLuint comp_prog = 0; static GLint comp_uextra = -1, comp_uthud = -1, comp_utrect = -1; if (comp_prog != CompositorShader) { comp_prog = CompositorShader; comp_uextra = glGetUniformLocation(CompositorShader, \"uExtra\"); comp_uthud = glGetUniformLocation(CompositorShader, \"uTextHud\"); comp_utrect = glGetUniformLocation(CompositorShader, \"uTextRect\"); } if (comp_uextra >= 0) glUniform1i(comp_uextra, (ScreenW / ScaleFactor - 256) / 2); if (comp_uthud >= 0) glUniform4fv(comp_uthud, 1, ffcc_text_hud); if (comp_utrect >= 0) glUniform4fv(comp_utrect, 1, GPU2D.Num == 0 ? ffcc_text_rect : ffcc_text_none); } // ffcc patch\n\n    glBindBufferBase(GL_UNIFORM_BUFFER, 20, LayerConfigUBO);\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(LayerConfig), &LayerConfig);\n"
  "    glBufferData(GL_UNIFORM_BUFFER, sizeof(LayerConfig), &LayerConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBufferSubData(GL_UNIFORM_BUFFER,\n                    0,\n                    offsetof(sSpriteConfig, uOAM) + (NumSprites * sizeof(cfg.uOAM[0])),\n                    &cfg);\n"
  "    glBufferData(GL_UNIFORM_BUFFER, sizeof(cfg), &cfg, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(CompositorConfig), &CompositorConfig);\n"
  "    glBufferData(GL_UNIFORM_BUFFER, sizeof(CompositorConfig), &CompositorConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBufferSubData(GL_ARRAY_BUFFER, 0, vtxnum * 3 * sizeof(u16), SpritePreVtxData);\n"
  "    glBufferData(GL_ARRAY_BUFFER, vtxnum * 3 * sizeof(u16), SpritePreVtxData, GL_STREAM_DRAW); // ffcc patch: orphan VBO\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBufferSubData(GL_ARRAY_BUFFER, 0, vtxnum * 5 * sizeof(u16), SpriteVtxData);\n"
  "    glBufferData(GL_ARRAY_BUFFER, vtxnum * 5 * sizeof(u16), SpriteVtxData, GL_STREAM_DRAW); // ffcc patch: orphan VBO\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "u16* vtxbuf = SpriteVtxData;\n    int vtxnum = 0;\n"
  "u16* vtxbuf = SpriteVtxData;\n    int vtxnum = 0;\n    // ffcc patch: the HUD of engine A. A cluster of touching sprites at the left or right edge of the screen is scaled\n    // (FfccHudScale %) about the screen's corner, and with FfccHudEdges moved out to the edge of the wide picture.\n    {\n        float hud[128][4];\n        for (int i = 0; i < 128; i++) { hud[i][0] = hud[i][1] = hud[i][2] = 0; hud[i][3] = 1; }\n        if (GPU2D.Num == 0 && !window) ffcc_text_rect[0] = ffcc_text_rect[2] = 0;\n        if (GPU2D.Num == 0 && !window && (FfccHudEdges || FfccHudScale != 100))\n        {\n            const int n = NumSprites;\n            int x0[128], y0[128], x1[128], y1[128], par[128];\n            bool ok[128];\n            for (int i = 0; i < n; i++)\n            {\n                auto& sp = SpriteConfig.uOAM[i];\n                par[i] = i;\n                x0[i] = sp.Position[0]; y0[i] = sp.Position[1] & 0xFF;  // (melonDS keeps the wrapped copy: -92 is 164)\n                if (y0[i] >= 224) y0[i] -= 256;\n                x1[i] = x0[i] + sp.BoundSize[0]; y1[i] = y0[i] + sp.BoundSize[1];\n                ok[i] = sp.OBJMode != 2 && x1[i] > 0 && x0[i] < 256 && y1[i] > 0 && y0[i] < 192;\n            }\n            auto find = [&](int a) { while (par[a] != a) a = par[a] = par[par[a]]; return a; };\n            for (int i = 0; i < n; i++)\n                for (int j = i + 1; j < n; j++)\n                    if (ok[i] && ok[j] && x0[i] <= x1[j] + 1 && x0[j] <= x1[i] + 1 && y0[i] <= y1[j] + 1 && y0[j] <= y1[i] + 1)\n                        par[find(j)] = find(i);\n            int cx0[128], cy0[128], cx1[128], cy1[128];\n            for (int i = 0; i < n; i++) { cx0[i] = cy0[i] = 1 << 20; cx1[i] = cy1[i] = -(1 << 20); }\n            for (int i = 0; i < n; i++)\n            {\n                if (!ok[i]) continue;\n                const int r = find(i);\n                cx0[r] = std::min(cx0[r], x0[i]); cy0[r] = std::min(cy0[r], y0[i]);\n                cx1[r] = std::max(cx1[r], x1[i]); cy1[r] = std::max(cy1[r], y1[i]);\n            }\n            const float scale = FfccHudScale / 100.0f;\n            for (int i = 0; i < n; i++)\n            {\n                if (!ok[i]) continue;\n                const int r = find(i);\n                if (cx1[r] - cx0[r] > 150 || cy1[r] - cy0[r] > 110) continue;\n                const bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n                if (left == right) continue;\n                const bool top = cy0[r] <= 24, bottom = !top && cy1[r] >= 168;\n                hud[i][0] = left ? 0.0f : 256.0f;\n                hud[i][1] = top ? 0.0f : bottom ? 192.0f : (cy0[r] + cy1[r]) * 0.5f;\n                hud[i][2] = FfccHudEdges ? (left ? -(float)FfccWideExtra : (float)FfccWideExtra) : 0.0f;\n                hud[i][3] = scale;\n                // The item icon is up: the pickup text is beside it. (The HUD cluster is 145 pixels wide, a dialog's speaker\n                // portrait, also at the bottom left, only 64: its text must stay where the dialog put it.)\n                if (left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100)\n                {\n                    ffcc_text_hud[0] = 0; ffcc_text_hud[1] = 192; ffcc_text_hud[2] = hud[i][2]; ffcc_text_hud[3] = scale;\n                    ffcc_text_rect[0] = 0; ffcc_text_rect[1] = (float)cy0[r]; ffcc_text_rect[2] = 200; ffcc_text_rect[3] = 162;\n                }\n            }\n        }\n        static GLuint ffcc_uhud_prog = 0; static GLint ffcc_uhud_loc = -1; if (ffcc_uhud_prog != SpriteShader) { ffcc_uhud_prog = SpriteShader; ffcc_uhud_loc = glGetUniformLocation(SpriteShader, \"uHud\"); } if (ffcc_uhud_loc >= 0) glUniform4fv(ffcc_uhud_loc, 128, &hud[0][0]);\n    }\n")
# The HUD clusters moved out to the wide picture's edges this frame (engine A), so the frontend can map a touch on one
# back to the DS pixel the game sees: FfccHudMoved = x0, y0, x1, y1 (DS pixels, before the move), x offset.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "extern int FfccWideExtra, FfccHudEdges, FfccHudScale; // ffcc patch\n"
  "extern int FfccWideExtra, FfccHudEdges, FfccHudScale; // ffcc patch\nint FfccHudMoved[32][5]; int FfccHudMovedCount = 0; // ph patch\nint FfccHudSides = 0; // ph patch\nint FfccHudProfile = 0; // the game's HUD (gx_hook.hpp: 1 menu bar at the right, 2 hanging clusters, 4 hearts at the top left)\nint FfccHudEdgeMid = 0; // a vehicle's controls at a side edge, mid-height (gx_hook.hpp: the ship's lever)\nint FfccHudSeen = 1000; // frames since the game's HUD was last on engine A's screen\n")
# FfccHudSides: in the HUD's bands (the top 56 rows, the bottom 42) a cluster goes to the side of the screen it is on
# even when it does not touch the edge (the rupee count beside its icon), and the menu bar that slides out at the bottom
# (as wide as the screen) stays with the Menu button. FfccHudProfile says where the game has things (the runtime's
# HudProfile): bit 1, the Menu button is at the right (Spirit Tracks; else at the left, Phantom Hourglass); bit 2, a
# cluster hanging from the top edge counts too, whatever its length (Spirit Tracks' train horn cord, which swings and is
# pulled); bit 4, the hearts at the top left show that the HUD is up (Phantom Hourglass, FfccHudSeen). FfccHudEdgeMid
# (ntr::set_hud_edge_controls): a cluster at a side edge in the middle band goes to its edge too - a vehicle's
# controls, set by the game while it runs (Phantom Hourglass's Go / Stop lever), never on foot (torches stay put).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "            const float scale = FfccHudScale / 100.0f;\n"
  "            const float scale = FfccHudScale / 100.0f;\n            bool ph_bot_left = false, ph_bot_right = false; // ph patch: bottom-band non-edge sprites only follow a real bottom-edge HUD anchor\n            for (int r = 0; r < n; r++)\n            {\n                if (!ok[r] || par[r] != r) continue;\n                const int cw = cx1[r] - cx0[r], ch = cy1[r] - cy0[r];\n                if (cw >= 32 && cw <= 150 && (cx0[r] <= 4 || cx1[r] >= 252) && (cy1[r] <= 56 || cy0[r] >= 150)) { ph_seen = true; FfccHudSeen = 0; }\n                const bool mbar = FfccHudSides && cy0[r] >= 150 && ch <= 48;\n                if ((cw <= 150 || mbar) && ch <= 110 && cy0[r] >= 150)\n                {\n                    bool bl = cx0[r] <= 4, br = cx1[r] >= 252;\n                    if (mbar && bl && br) { if (FfccHudProfile & 1) bl = false; else br = false; }\n                    if (bl) ph_bot_left = true;\n                    if (br) ph_bot_right = true;\n                }\n            }\n            const bool ph_hud_active = !FfccHudSides || ph_seen;\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                if (cx1[r] - cx0[r] > 150 || cy1[r] - cy0[r] > 110) continue;\n                const bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n"
  "                if (!ph_hud_active) continue; // ph patch: keep sprites in place outside active HUD (e.g. Shop Buy/Quit)\n                const bool menu_bar = FfccHudSides && cy0[r] >= 150 && cy1[r] - cy0[r] <= 48; // ffcc patch (FfccHudSides, FfccHudProfile)\n                const bool hanging = FfccHudSides && (FfccHudProfile & 2) && cy0[r] <= 2; // from the top edge (the horn cord: pulled down it is long and joins the train lever at the right edge, 52 wide)\n                if ((cx1[r] - cx0[r] > 150 && !menu_bar) || (cy1[r] - cy0[r] > 110 && !(hanging && cx1[r] - cx0[r] <= 64))) continue;\n                const bool edge_mid = FfccHudEdgeMid && (cx0[r] <= 4 || cx1[r] >= 252) && cx1[r] - cx0[r] <= 64; // (a vehicle's controls at the edge: the ship's lever)\n                if (FfccHudSides && cy0[r] > 56 && cy1[r] < 150 && !hanging && !edge_mid) continue; // ph patch: keep mid-screen sprites in place (e.g. torch flames)\n                bool left = cx0[r] <= 4, right = cx1[r] >= 252;\n                if (FfccHudSides && !left && !right)\n                {\n                    if (cy1[r] <= 56 || hanging) { left = cx1[r] <= 128; right = cx0[r] >= 128; }\n                    else if (cy0[r] >= 150) { left = ph_bot_left && cx1[r] <= 128; right = ph_bot_right && cx0[r] >= 128; }\n                }\n                if (menu_bar && left && right) { if (FfccHudProfile & 1) left = false; else right = false; } // (with the Menu button)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                if (left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100)\n"
  "                if (!FfccHudSides && left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100) // (ph patch: FFCC's pickup text)\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        if (GPU2D.Num == 0 && !window) ffcc_text_rect[0] = ffcc_text_rect[2] = 0;\n"
  "        if (GPU2D.Num == 0 && !window) ffcc_text_rect[0] = ffcc_text_rect[2] = 0;\n        if (GPU2D.Num == 0 && !window) FfccHudMovedCount = 0; // ph patch\n        bool ph_recorded[128] = {};\n        bool ph_seen = false;\n        if (GPU2D.Num == 0 && !window) // the HUD is up: a sprite at a side edge in the top or bottom band (Menu, Items, the train timer), or the hearts\n        {\n            for (int i = 0; i < NumSprites && !ph_seen; i++)\n            {\n                auto& sp = SpriteConfig.uOAM[i];\n                int sx0 = sp.Position[0], sy0 = sp.Position[1] & 0xFF;\n                if (sy0 >= 224) sy0 -= 256;\n                const int sx1 = sx0 + sp.BoundSize[0], sy1 = sy0 + sp.BoundSize[1];\n                if (sp.OBJMode == 2 || sx1 <= 0 || sx0 >= 256 || sy1 <= 0 || sy0 >= 192) continue;\n                if (sp.BoundSize[0] >= 32 && (sx0 <= 4 || sx1 >= 252) && (sy1 <= 56 || sy0 >= 150)) ph_seen = true; // (32 wide: not a dialogue's 16-pixel next arrow; they slide away while Link walks)\n                if ((FfccHudProfile & 4) && sx0 <= 16 && sy0 >= -4 && sy0 <= 10 && sy1 <= 28) ph_seen = true; // the hearts, top left (always up in play; they sit at y -1)\n            }\n            FfccHudSeen = ph_seen ? 0 : std::min(FfccHudSeen + 1, 1000);\n        }\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                hud[i][3] = scale;\n"
  "                hud[i][3] = scale;\n                if (FfccHudEdges && !window && !ph_recorded[r] && FfccHudMovedCount < 32) // ph patch\n                {\n                    ph_recorded[r] = true;\n                    int* m = FfccHudMoved[FfccHudMovedCount++];\n                    m[0] = cx0[r]; m[1] = cy0[r]; m[2] = cx1[r]; m[3] = cy1[r]; m[4] = (int)hud[i][2];\n                }\n")
# FfccHudSides: a sprite moved last frame that is still in the same place with the same picture keeps its move, even
# when it now touches something too big to move (the Menu button under a dialogue box).
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "                }\n            }\n        }\n        static GLuint ffcc_uhud_prog = 0; static GLint ffcc_uhud_loc = -1; if (ffcc_uhud_prog != SpriteShader) { ffcc_uhud_prog = SpriteShader; ffcc_uhud_loc = glGetUniformLocation(SpriteShader, \"uHud\"); } if (ffcc_uhud_loc >= 0) glUniform4fv(ffcc_uhud_loc, 128, &hud[0][0]);\n"
  "                }\n            }\n            if (FfccHudSides) // ph patch\n            {\n                static int ph_prev_n = 0;\n                static int ph_prev[128][5];  // tile, palette, x, y, offset\n                if (!ph_hud_active) ph_prev_n = 0;\n                else\n                {\n                    for (int i = 0; i < n; i++)\n                    {\n                        if (!ok[i] || hud[i][2] != 0.0f) continue;\n                        const auto& sp = SpriteConfig.uOAM[i];\n                        for (int k = 0; k < ph_prev_n; k++)\n                        {\n                            if (ph_prev[k][0] != (int)sp.TileOffset || ph_prev[k][1] != (int)sp.PalOffset || ph_prev[k][2] != x0[i] || ph_prev[k][3] != y0[i]) continue;\n                            hud[i][0] = 0; hud[i][1] = 0; hud[i][2] = (float)ph_prev[k][4]; hud[i][3] = scale;\n                            if (FfccHudMovedCount < 32)\n                            {\n                                int* m = FfccHudMoved[FfccHudMovedCount++];\n                                m[0] = x0[i]; m[1] = y0[i]; m[2] = x1[i]; m[3] = y1[i]; m[4] = ph_prev[k][4];\n                            }\n                            break;\n                        }\n                    }\n                    ph_prev_n = 0;\n                    for (int i = 0; i < n; i++)\n                    {\n                        if (!ok[i] || hud[i][2] == 0.0f) continue;\n                        const auto& sp = SpriteConfig.uOAM[i];\n                        int* q = ph_prev[ph_prev_n++];\n                        q[0] = (int)sp.TileOffset; q[1] = (int)sp.PalOffset; q[2] = x0[i]; q[3] = y0[i]; q[4] = (int)hud[i][2];\n                    }\n                }\n            }\n        }\n        static GLuint ffcc_uhud_prog = 0; static GLint ffcc_uhud_loc = -1; if (ffcc_uhud_prog != SpriteShader) { ffcc_uhud_prog = SpriteShader; ffcc_uhud_loc = glGetUniformLocation(SpriteShader, \"uHud\"); } if (ffcc_uhud_loc >= 0) glUniform4fv(ffcc_uhud_loc, 128, &hud[0][0]);\n")
# The 2018 Adreno 5xx driver (LG V30, Snapdragon 835: OpenGL ES 3.2 V@251.0) crashes inside its own buffer checks
# (EsxContext::ValidateBufferBindings / BufferObjectDisableReorderCheck, a null pointer) on the compositor's second draw of
# a frame, with the GPU and Compute renderers alike. Sending the queued work first (glFlush) avoids it; only on Adreno 5xx,
# where it was found (nds-recomp-manager tools/phone-survey, 2026-10-29). Other GPUs draw as before.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBindBuffer(GL_ARRAY_BUFFER, Parent.RectVtxBuffer);\n    glBindVertexArray(Parent.RectVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, 2*3);\n\n    glDisable(GL_SCISSOR_TEST);\n}"
  "    // ph patch: Adreno 5xx drivers crash on this draw unless the queued work is sent first (third_party/CMakeLists.txt)\n    static const bool ph_adreno5 = [] { const char* r = (const char*)glGetString(GL_RENDERER); return r && std::string(r).find(\"Adreno (TM) 5\") != std::string::npos; }();\n    if (ph_adreno5) glFlush();\n    glBindBuffer(GL_ARRAY_BUFFER, Parent.RectVtxBuffer);\n    glBindVertexArray(Parent.RectVtxArray);\n    glDrawArrays(GL_TRIANGLES, 0, 2*3);\n\n    glDisable(GL_SCISSOR_TEST);\n}")
# Widescreen, the game's letterbox: a cutscene (both games) shows its 3D through window 0, a rectangle almost as wide
# as the DS's screen (7..249) with bars above and below. Its x range is in DS pixels, so the wide picture's sides fell
# outside it and stayed black: the scene looked 4:3. A window spanning nearly the whole width now spans the wide picture
# too (the compositor's x runs from -extra to 256 + extra); narrower windows (a spotlight) keep their place.
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        if (x0 <= x1)\n        {\n            cfg.WinPos[0] = x0;\n            cfg.WinPos[1] = x1;\n"
  "        if (x0 <= x1)\n        {\n            cfg.WinPos[0] = x0;\n            cfg.WinPos[1] = x1;\n            if (FfccWideExtra && x0 <= 16 && x1 >= 240) { cfg.WinPos[0] = -FfccWideExtra; cfg.WinPos[1] = 256 + FfccWideExtra; } // ffcc patch: a letterbox spans the wide picture\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "        if (x0 <= x1)\n        {\n            cfg.WinPos[2] = x0;\n            cfg.WinPos[3] = x1;\n"
  "        if (x0 <= x1)\n        {\n            cfg.WinPos[2] = x0;\n            cfg.WinPos[3] = x1;\n            if (FfccWideExtra && x0 <= 16 && x1 >= 240) { cfg.WinPos[2] = -FfccWideExtra; cfg.WinPos[3] = 256 + FfccWideExtra; } // ffcc patch\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBindBuffer(GL_UNIFORM_BUFFER, SpriteScanlineConfigUBO);\n    glBufferSubData(GL_UNIFORM_BUFFER,\n                    ystart * sizeof(s32),\n                    (yend - ystart) * sizeof(s32),\n                    &SpriteScanlineConfig.uMosaicLine[ystart]);\n"
  "    glBindBuffer(GL_UNIFORM_BUFFER, SpriteScanlineConfigUBO);\n    if (ystart == 0 && yend == 192)\n        glBufferData(GL_UNIFORM_BUFFER, sizeof(SpriteScanlineConfig), &SpriteScanlineConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n    else\n        glBufferSubData(GL_UNIFORM_BUFFER,\n                        ystart * sizeof(s32),\n                        (yend - ystart) * sizeof(s32),\n                        &SpriteScanlineConfig.uMosaicLine[ystart]);\n")
ffcc_patch(gpu2d_gl_src GPU2D_OpenGL.cpp "    glBindBuffer(GL_UNIFORM_BUFFER, ScanlineConfigUBO);\n    glBufferSubData(GL_UNIFORM_BUFFER,\n                    ystart * sizeof(sScanlineConfig::sScanline),\n                    (yend - ystart) * sizeof(sScanlineConfig::sScanline),\n                    &ScanlineConfig.uScanline[ystart]);\n"
  "    glBindBuffer(GL_UNIFORM_BUFFER, ScanlineConfigUBO);\n    if (ystart == 0 && yend == 192)\n        glBufferData(GL_UNIFORM_BUFFER, sizeof(ScanlineConfig), &ScanlineConfig, GL_STREAM_DRAW); // ffcc patch: orphan UBO\n    else\n        glBufferSubData(GL_UNIFORM_BUFFER,\n                        ystart * sizeof(sScanlineConfig::sScanline),\n                        (yend - ystart) * sizeof(sScanlineConfig::sScanline),\n                        &ScanlineConfig.uScanline[ystart]);\n")
ffcc_write_patched(gpu2d_gl_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU2D_OpenGL.cpp)

# NDSCart.cpp: fast cartridge transfers. The game reads the card with the CPU waiting on every word, at the card's
# speed (about 26 KB a frame with its gap settings), so loading an effect in combat stalls the game for frames. With
# FfccFastCart set, a transfer has no gaps and a word takes 4 cycles. Declared in runtime/src/gx_hook.hpp.
file(READ ${MS}/NDSCart.cpp ndscart_src)
string(REPLACE "\r\n" "\n" ndscart_src "${ndscart_src}")
ffcc_patch(ndscart_src NDSCart.cpp "using Platform::LogLevel;\n"
  "using Platform::LogLevel;\n\n// ffcc patch\nbool FfccFastCart = false;\n")
ffcc_patch(ndscart_src NDSCart.cpp "    if (datasize) cmddelay += ((ROMCnt >> 16) & 0x3F);\n"
  "    if (datasize) cmddelay += ((ROMCnt >> 16) & 0x3F);\n    if (FfccFastCart) { xfercycle = 1; cmddelay = 8; } // ffcc patch\n")
ffcc_patch(ndscart_src NDSCart.cpp "        delay += ((ROMCnt >> 16) & 0x3F);\n\n    Parent.NDS.ScheduleEvent(ROMTransferEvent, false, xfercycle * delay, ROMTransfer_ReceiveData, 0);\n"
  "        delay += ((ROMCnt >> 16) & 0x3F);\n    if (FfccFastCart) { xfercycle = 1; delay = 4; } // ffcc patch\n\n    Parent.NDS.ScheduleEvent(ROMTransferEvent, false, xfercycle * delay, ROMTransfer_ReceiveData, 0);\n")
ffcc_write_patched(ndscart_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDSCart.cpp)

# NDS.cpp: the CPU sync interval and mic_fast, composed on one read of the pristine source (a second
# block reading and writing the same generated file would overwrite the first block's output).
# The sync interval: NextTarget caps every scheduler iteration at kMaxIterationCycles (64 system
# cycles), so with nothing else pending the two CPUs hand over every 64 cycles. FfccMaxIterationCycles makes
# the cap a runtime option (sync_cycles, default 64 = melonDS's value); events still fire exactly on time,
# since NextTarget takes the earlier of the cap and the next event.
file(READ ${MS}/NDS.cpp nds_src)
string(REPLACE "\r\n" "\n" nds_src "${nds_src}")
ffcc_patch(nds_src NDS.cpp "const s32 kMaxIterationCycles = 64;\n"
  "const s32 kMaxIterationCycles = 64;\ns32 FfccMaxIterationCycles = kMaxIterationCycles; // ffcc patch (sync interval)\n")
ffcc_patch(nds_src NDS.cpp "    u64 max = SysTimestamp + kMaxIterationCycles;\n"
  "    u64 max = SysTimestamp + FfccMaxIterationCycles; // ffcc patch (sync interval)\n")
# mic_fast: the runtime (runtime.cpp) samples PH's silent microphone natively once a frame and sets
# this; the ARM7 timer-3 IRQ (the SDK mic auto-sampler, 8 kHz) is then never raised. Option mic_fast.
ffcc_patch(nds_src NDS.cpp "void NDS::SetIRQ(u32 cpu, u32 irq)\n{\n"
  "bool FfccMicIrqOff = false; // ffcc patch (mic_fast)\n\nvoid NDS::SetIRQ(u32 cpu, u32 irq)\n{\n    if (FfccMicIrqOff && cpu == 1 && irq == IRQ_Timer3) return; // ffcc patch (mic_fast)\n")
ffcc_write_patched(nds_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDS.cpp)
# RTC.cpp / SPU.cpp: event batching (options rtc_batch, spu_batch). ~548 RTC + ~547 SPU events a frame each cut
# the ARM7 into another slice. Batching N ticks/samples per event runs the same code in the same order, at most
# N-1 ticks late; RTC ticks only batch while no RTC interrupt mode is on (StatusReg2 INT1/INT2 off).
# 1 = melonDS's behaviour.
file(READ ${MS}/RTC.cpp rtc_src)
string(REPLACE "\r\n" "\n" rtc_src "${rtc_src}")
ffcc_patch(rtc_src RTC.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\n\nint FfccRtcBatch = 1; // ffcc patch (rtc_batch)\n")
ffcc_patch(rtc_src RTC.cpp "    s32 sysclock = 33513982 + TimerError;\n    s32 delay = sysclock >> 15;\n    TimerError = sysclock & 0x7FFF;\n\n    NDS.ScheduleEvent(Event_RTC, !first, delay, 0, 0);\n"
  "    // ffcc patch (rtc_batch): N ticks per event while no RTC interrupt mode is on\n    const u32 ffcc_n = (FfccRtcBatch > 1 && !(State.StatusReg2 & 0x4F)) ? u32(FfccRtcBatch) : 1;\n    s32 delay = 0;\n    for (u32 ffcc_i = 0; ffcc_i < ffcc_n; ffcc_i++)\n    {\n        s32 sysclock = 33513982 + TimerError;\n        delay += sysclock >> 15;\n        TimerError = sysclock & 0x7FFF;\n    }\n\n    NDS.ScheduleEvent(Event_RTC, !first, delay, 0, ffcc_n);\n")
ffcc_patch(rtc_src RTC.cpp "void RTC::ClockTimer(u32 param)\n{\n    ClockCount++;\n"
  "void RTC::ClockTimer(u32 param)\n{\n    for (u32 ffcc_i = 1; ffcc_i < param; ffcc_i++) // ffcc patch (rtc_batch): the batch's earlier ticks\n    {\n        ClockCount++;\n        if (!(ClockCount & 0x7FFF)) CountSecond();\n        else if ((ClockCount & 0x7FFF) == 4) State.IRQFlag &= ~0x01;\n        ProcessIRQ(1);\n    }\n    ClockCount++;\n")
ffcc_write_patched(rtc_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/RTC.cpp)
file(READ ${MS}/SPU.cpp spu_src)
string(REPLACE "\r\n" "\n" spu_src "${spu_src}")
ffcc_patch(spu_src SPU.cpp "void SPU::Mix(u32 spucycles)\n{\n"
  "int FfccSpuBatch = 1; // ffcc patch (spu_batch)\nstatic bool FfccSpuInner = false;\n\nvoid SPU::Mix(u32 spucycles)\n{\n    if (FfccSpuBatch > 1 && !FfccSpuInner) // ffcc patch (spu_batch): N samples per event\n    {\n        FfccSpuInner = true;\n        const int ffcc_n = FfccSpuBatch;\n        for (int ffcc_i = 0; ffcc_i < ffcc_n; ffcc_i++) Mix(spucycles);\n        FfccSpuInner = false;\n        NDS.ScheduleEvent(Event_SPU, true, MixInterval * ffcc_n, 0, MixInterval >> 1);\n        return;\n    }\n")
ffcc_patch(spu_src SPU.cpp "    NDS.ScheduleEvent(Event_SPU, true, MixInterval, 0, MixInterval >> 1);\n}\n"
  "    if (!FfccSpuInner) NDS.ScheduleEvent(Event_SPU, true, MixInterval, 0, MixInterval >> 1);\n}\n")
ffcc_write_patched(spu_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPU.cpp)
# SPI.cpp: instant transfers to the touchscreen controller (device 2: touch and the mic). PH runs the SDK's
# 8 kHz mic auto-sampler all game (~400 SPI bytes a frame, each a 128-cycle Event_SPITransfer the ARM7
# busy-polls). The device answers inside Write, so finishing the transfer there changes no data the ARM7
# reads. Option spi_instant.
file(READ ${MS}/SPI.cpp spi_src)
string(REPLACE "\r\n" "\n" spi_src "${spi_src}")
ffcc_patch(spi_src SPI.cpp "void SPIHost::WriteData(u8 val)\n{\n"
  "bool FfccSpiInstant = false; // ffcc patch (spi_instant)\n\nvoid SPIHost::WriteData(u8 val)\n{\n")
ffcc_patch(spi_src SPI.cpp "    // SPI transfers one bit per cycle -> 8 cycles per byte\n    u32 delay = 8 * (8 << (Cnt & 0x3));\n"
  "    if (FfccSpiInstant && dev == SPIDevice_TSC) // ffcc patch (spi_instant): done at once\n    {\n        TransferDone(0);\n        return;\n    }\n\n    // SPI transfers one bit per cycle -> 8 cycles per byte\n    u32 delay = 8 * (8 << (Cnt & 0x3));\n")
ffcc_write_patched(spi_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPI.cpp)

# The compute renderer, also on the phone (ph patch): OpenGL ES 3.2 shaders in GPU3D_Compute.cpp, and its shader header
# made GLSL ES by gles_compute_fixes.cmake (written beside it, so its #include "GPU3D_Compute_shaders.h" finds that).
# tools/check_gles_compute.py checks them.
file(READ ${MS}/GPU3D_Compute.cpp gpu3d_compute_src)
string(REPLACE "\r\n" "\n" gpu3d_compute_src "${gpu3d_compute_src}")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "namespace melonDS\n{\n\nComputeRenderer3D::ComputeRenderer3D"
  "namespace melonDS\n{\n\nextern int FfccWideExtra; // ph patch\nint FfccComputeOutputWidth = 0; // ph patch: padded width in DS pixels for the 2D compositor's texture coordinates\n\nComputeRenderer3D::ComputeRenderer3D")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    shaderSource += \"#version 430 core\\n\";\n"
  "#ifdef __ANDROID__\n    // ph patch: OpenGL ES 3.2 on the phone (its shaders made GLSL ES by third_party/gles_compute_fixes.cmake).\n    // Every sampler and image type needs a precision.\n    shaderSource += \"#version 320 es\\n\"\n                    \"precision highp float;\\nprecision highp int;\\nprecision highp usampler2D;\\n\"\n                    \"precision highp usampler2DArray;\\nprecision highp sampler2DArray;\\n\"\n                    \"precision highp uimageBuffer;\\nprecision highp image2D;\\n\";\n#else\n    shaderSource += \"#version 430 core\\n\";\n#endif\n")
# (The final pass writes the 3D picture as an image; the 2D compositor then samples it as a texture, which needs the
# texture-fetch barrier too. Desktop drivers forgive its absence; a phone GPU's deferred work need not.)
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);\n"
  "    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT); // ph patch\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    ScaleFactor = scale;\n    ScreenWidth = 256 * ScaleFactor;\n    ScreenHeight = 192 * ScaleFactor;\n"
  "    ScaleFactor = scale;\n    ScreenWidth = (256 + 2 * FfccWideExtra) * ScaleFactor; // ph patch: keep the compute target aligned with the widened 3D viewport\n    ScreenHeight = 192 * ScaleFactor;\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    CoarseTileW = CoarseTileCountX * TileSize;\n    CoarseTileH = CoarseTileCountY * TileSize;\n"
  "    CoarseTileW = CoarseTileCountX * TileSize;\n    CoarseTileH = CoarseTileCountY * TileSize;\n    ScreenWidth = ((ScreenWidth + CoarseTileW - 1) / CoarseTileW) * CoarseTileW; // ph patch: pad the hidden edge for whole compute tiles\n    FfccComputeOutputWidth = ScreenWidth / ScaleFactor; // ph patch\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glDispatchCompute(TilesPerLine*TileLines/ClearCoarseBinMaskLocalSize, 1, 1);\n"
  "    glDispatchCompute((TilesPerLine*TileLines + ClearCoarseBinMaskLocalSize - 1)/ClearCoarseBinMaskLocalSize, 1, 1); // ph patch: clear the padded tile range\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    if (ylen == 0)\n    {\n        span->Increment = 0;\n    }\n    else if (ylen == xlen)\n"
  "    if (ylen <= 0) // ph patch: guard against inverted sub-pixel spans\n    {\n        span->Increment = 0;\n    }\n    else if (ylen == xlen)\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    u32 numVariants = 0, prevVariant, prevTexLayer;\n    Variant variants[MaxVariants];\n    u32 capLastVariant[16] = {0};\n\n    bool enableTextureMaps = GPU3D.RenderDispCnt & (1<<0);\n\n    for (int i = 0; i < GPU3D.RenderNumPolygons; i++)\n    {\n        Polygon* polygon = GPU3D.RenderPolygonRAM[i];\n\n        u32 nverts = polygon->NumVertices;\n        u32 vtop = polygon->VTop, vbot = polygon->VBottom;\n\n        u32 curVL = vtop, curVR = vtop;\n        u32 nextVL, nextVR;\n\n        RenderPolygons[i].FirstXSpan = numSetupIndices;\n        RenderPolygons[i].Attr = polygon->Attr;\n\n        bool foundVariant = false;\n        if (i > 0)\n        {\n            // if the whole texture attribute matches\n            // the texture layer will also match\n            Polygon* prevPolygon = GPU3D.RenderPolygonRAM[i - 1];\n"
  "    u32 numVariants = 0, prevVariant = 0, prevTexLayer = 0;\n    bool hasPrevVariant = false;\n    Polygon* prevVariantPoly = nullptr;\n    Variant variants[MaxVariants];\n    u32 capLastVariant[16] = {0};\n\n    bool enableTextureMaps = GPU3D.RenderDispCnt & (1<<0);\n\n    for (int i = 0; i < GPU3D.RenderNumPolygons; i++)\n    {\n        Polygon* polygon = GPU3D.RenderPolygonRAM[i];\n\n        u32 nverts = polygon->NumVertices;\n        if (polygon->Degenerate || nverts < 3) // ph patch: skip degenerate/w==0 polygons as Soft and OpenGL renderers do\n        {\n            RenderPolygons[i].FirstXSpan = numSetupIndices;\n            RenderPolygons[i].Attr = polygon->Attr;\n            RenderPolygons[i].Variant = 0;\n            RenderPolygons[i].TextureLayer = 0.0f;\n            RenderPolygons[i].YTop = ScreenHeight;\n            RenderPolygons[i].YBot = 0;\n            RenderPolygons[i].XMin = ScreenWidth;\n            RenderPolygons[i].XMax = 0;\n            RenderPolygons[i].XMinY = ScreenHeight;\n            RenderPolygons[i].XMaxY = 0;\n            continue;\n        }\n\n        u32 vtop = 0, vbot = 0;\n        u32 curVL = 0, curVR = 0;\n        u32 nextVL = 0, nextVR = 0;\n\n        RenderPolygons[i].FirstXSpan = numSetupIndices;\n        RenderPolygons[i].Attr = polygon->Attr;\n\n        bool foundVariant = false;\n        if (hasPrevVariant)\n        {\n            // if the whole texture attribute matches\n            // the texture layer will also match\n            Polygon* prevPolygon = prevVariantPoly;\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "        RenderPolygons[i].Variant = prevVariant;\n        RenderPolygons[i].TextureLayer = (float)prevTexLayer;\n\n        if (polygon->FacingView)\n        {\n            nextVL = curVL + 1;\n            if (nextVL >= nverts) nextVL = 0;\n            nextVR = curVR - 1;\n            if ((s32)nextVR < 0) nextVR = nverts - 1;\n        }\n        else\n        {\n            nextVL = curVL - 1;\n            if ((s32)nextVL < 0) nextVL = nverts - 1;\n            nextVR = curVR + 1;\n            if (nextVR >= nverts) nextVR = 0;\n        }\n\n        s32 scaledPositions[10][2];\n        s32 ytop = ScreenHeight, ybot = 0;\n        for (int i = 0; i < polygon->NumVertices; i++)\n        {\n            if (HiresCoordinates)\n            {\n                scaledPositions[i][0] = (polygon->Vertices[i]->HiresPosition[0] * ScaleFactor) >> 4;\n                scaledPositions[i][1] = (polygon->Vertices[i]->HiresPosition[1] * ScaleFactor) >> 4;\n            }\n            else\n            {\n                scaledPositions[i][0] = polygon->Vertices[i]->FinalPosition[0] * ScaleFactor;\n                scaledPositions[i][1] = polygon->Vertices[i]->FinalPosition[1] * ScaleFactor;\n            }\n            ytop = std::min(scaledPositions[i][1], ytop);\n            ybot = std::max(scaledPositions[i][1], ybot);\n        }\n        RenderPolygons[i].YTop = ytop;\n        RenderPolygons[i].YBot = ybot;\n        RenderPolygons[i].XMin = ScreenWidth;\n        RenderPolygons[i].XMax = 0;\n\n        if (ybot == ytop)\n        {\n            vtop = 0; vbot = 0;\n\n            RenderPolygons[i].YBot++;\n\n            int j = 1;\n            if (scaledPositions[j][0] < scaledPositions[vtop][0]) vtop = j;\n            if (scaledPositions[j][0] > scaledPositions[vbot][0]) vbot = j;\n\n            j = nverts - 1;\n            if (scaledPositions[j][0] < scaledPositions[vtop][0]) vtop = j;\n            if (scaledPositions[j][0] > scaledPositions[vbot][0]) vbot = j;\n"
  "        RenderPolygons[i].Variant = prevVariant;\n        RenderPolygons[i].TextureLayer = (float)prevTexLayer;\n        hasPrevVariant = true;\n        prevVariantPoly = polygon;\n\n        // ph patch: compute vtop/vbot from scaledPositions (HiresCoordinates can reorder vertices tied in 1x FinalPosition)\n        s32 scaledPositions[10][2];\n        s32 ytop = ScreenHeight, ybot = 0, xtop = ScreenWidth, xbot = 0;\n        for (u32 k = 0; k < nverts; k++)\n        {\n            if (HiresCoordinates)\n            {\n                scaledPositions[k][0] = (polygon->Vertices[k]->HiresPosition[0] * ScaleFactor) >> 4;\n                scaledPositions[k][1] = (polygon->Vertices[k]->HiresPosition[1] * ScaleFactor) >> 4;\n            }\n            else\n            {\n                scaledPositions[k][0] = polygon->Vertices[k]->FinalPosition[0] * ScaleFactor;\n                scaledPositions[k][1] = polygon->Vertices[k]->FinalPosition[1] * ScaleFactor;\n            }\n            if (k == 0 || scaledPositions[k][1] < ytop)\n            {\n                xtop = scaledPositions[k][0];\n                ytop = scaledPositions[k][1];\n                vtop = k;\n            }\n            if (k == 0 || scaledPositions[k][1] > ybot ||\n                (scaledPositions[k][1] == ybot && scaledPositions[k][0] > xbot))\n            {\n                xbot = scaledPositions[k][0];\n                ybot = scaledPositions[k][1];\n                vbot = k;\n            }\n        }\n        curVL = vtop; curVR = vtop;\n        if (polygon->FacingView)\n        {\n            nextVL = curVL + 1;\n            if (nextVL >= nverts) nextVL = 0;\n            nextVR = curVR - 1;\n            if ((s32)nextVR < 0) nextVR = nverts - 1;\n        }\n        else\n        {\n            nextVL = curVL - 1;\n            if ((s32)nextVL < 0) nextVL = nverts - 1;\n            nextVR = curVR + 1;\n            if (nextVR >= nverts) nextVR = 0;\n        }\n        RenderPolygons[i].YTop = ytop;\n        RenderPolygons[i].YBot = ybot;\n        RenderPolygons[i].XMin = ScreenWidth;\n        RenderPolygons[i].XMax = 0;\n\n        if (ytop >= ScreenHeight || ybot < 0)\n        {\n            RenderPolygons[i].YTop = ScreenHeight;\n            RenderPolygons[i].YBot = 0;\n            continue;\n        }\n\n        if (ybot == ytop)\n        {\n            vtop = 0; vbot = 0;\n\n            RenderPolygons[i].YBot++;\n\n            for (u32 j = 1; j < nverts; j++)\n            {\n                if (scaledPositions[j][0] < scaledPositions[vtop][0]) vtop = j;\n                if (scaledPositions[j][0] > scaledPositions[vbot][0]) vbot = j;\n            }\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "            for (u32 y = ytop; y < ybot; y++)\n            {\n                if (y >= scaledPositions[nextVL][1] && curVL != polygon->VBottom)\n                {\n                    while (y >= scaledPositions[nextVL][1] && curVL != polygon->VBottom)\n"
  "            for (u32 y = ytop; y < ybot; y++)\n            {\n                if (y >= scaledPositions[nextVL][1] && curVL != vbot)\n                {\n                    while (y >= scaledPositions[nextVL][1] && curVL != vbot)\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "                if (y >= scaledPositions[nextVR][1] && curVR != polygon->VBottom)\n                {\n                    while (y >= scaledPositions[nextVR][1] && curVR != polygon->VBottom)\n"
  "                if (y >= scaledPositions[nextVR][1] && curVR != vbot)\n                {\n                    while (y >= scaledPositions[nextVR][1] && curVR != vbot)\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "            GLuint prevShader = 0;\n            s32 prevTexture = 0, prevSampler = 0;\n            for (int i = 0; i < numVariants; i++)\n            {\n                GLuint shader = 0;\n                if (variants[i].Texture == 0)\n                {\n                    shader = shadersNoTexture[variants[i].BlendMode];\n                }\n                else\n                {\n                    shader = shadersUseTexture[variants[i].BlendMode];\n\n                    GLuint texunit = 0;\n                    bool unitchange = false;\n                    if (variants[i].Texture != prevTexture)\n                    {\n                        bool iscap = (variants[i].Texture == (GLuint)-1 || variants[i].Texture == (GLuint)-2);\n                        bool previscap = (prevTexture == (GLuint)-1 || prevTexture == (GLuint)-2);\n                        if (iscap)\n                        {\n                            unitchange = true;\n                            if (variants[i].Texture == (GLuint)-1)\n                                texunit = 1;\n                            else\n                                texunit = 2;\n                        }\n                        else if (previscap)\n                            unitchange = true;\n\n                        if (texunit == 0)\n                            glBindTexture(GL_TEXTURE_2D_ARRAY, variants[i].Texture);\n                        prevTexture = variants[i].Texture;\n                    }\n                    if ((variants[i].Sampler != prevSampler) || unitchange)\n                    {\n                        glBindSampler(texunit, variants[i].Sampler);\n                        prevSampler = variants[i].Sampler;\n                    }\n                }\n"
  "            GLuint prevShader = 0;\n            GLuint prevTexture = 0;\n            GLuint prevSamplers[3] = {0, 0, 0};\n            for (int i = 0; i < numVariants; i++)\n            {\n                GLuint shader = 0;\n                if (variants[i].Texture == 0)\n                {\n                    shader = shadersNoTexture[variants[i].BlendMode];\n                }\n                else\n                {\n                    shader = shadersUseTexture[variants[i].BlendMode];\n\n                    // ph patch: track sampler per texture unit and compute texunit unconditionally for repeated capture variants\n                    GLuint texunit = (variants[i].Texture == (GLuint)-1) ? 1 : (variants[i].Texture == (GLuint)-2) ? 2 : 0;\n                    if (variants[i].Texture != prevTexture)\n                    {\n                        if (texunit == 0)\n                            glBindTexture(GL_TEXTURE_2D_ARRAY, variants[i].Texture);\n                        prevTexture = variants[i].Texture;\n                    }\n                    if (variants[i].Sampler != prevSamplers[texunit])\n                    {\n                        glBindSampler(texunit, variants[i].Sampler);\n                        prevSamplers[texunit] = variants[i].Sampler;\n                    }\n                }\n")
ffcc_patch(gpu3d_compute_src GPU3D_Compute.cpp "    glBindSampler(0, 0);\n    glBindSampler(1, 0);\n"
  "    glBindSampler(0, 0);\n    glBindSampler(1, 0);\n    glBindSampler(2, 0); // ph patch\n")
ffcc_write_patched(gpu3d_compute_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Compute.cpp)
file(READ ${MS}/GPU3D_Compute_shaders.h gpu3d_compute_sh)
string(REPLACE "\r\n" "\n" gpu3d_compute_sh "${gpu3d_compute_sh}")
ffcc_patch(gpu3d_compute_sh GPU3D_Compute_shaders.h "const std::string ClearCoarseBinMask =\n    BinningBuffer + R\"(\nlayout (local_size_x = ClearCoarseBinMaskLocalSize) in;\n\nvoid main()\n{\n    BinningMaskAndOffset[BinningCoarseMaskStart + gl_GlobalInvocationID.x*CoarseBinStride+0]"
  "const std::string ClearCoarseBinMask =\n    BinningBuffer + R\"(\nlayout (local_size_x = ClearCoarseBinMaskLocalSize) in;\n\nvoid main()\n{\n    if (gl_GlobalInvocationID.x >= uint(TilesPerLine*TileLines)) return; // ph patch: rounded dispatch\n    BinningMaskAndOffset[BinningCoarseMaskStart + gl_GlobalInvocationID.x*CoarseBinStride+0]")
ffcc_write_patched(gpu3d_compute_sh ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Compute_shaders.h)

# GPU.cpp: the constructor's SetRenderer() syncs VRAM captures for the *old* renderer before any is set, and
# VRAMCaptureBlockFlags is not cleared until Reset(). Leftover heap bytes in it made that call go through a null Rend:
# SIGSEGV at start on some launches (seen in PH on the LG V30, tombstone 2026-11-03). No renderer = nothing to sync.
file(READ ${MS}/GPU.cpp gpu_src)
string(REPLACE "\r\n" "\n" gpu_src "${gpu_src}")
ffcc_patch(gpu_src GPU.cpp "void GPU::SyncAllVRAMCaptures()\n{\n"
  "void GPU::SyncAllVRAMCaptures()\n{\n    if (!Rend) return; // ffcc patch: called from the constructor before a renderer exists\n")
# The frame timing log (frontend/src/perf_log.hpp): the CPU time melonDS spends in its renderers (3D and 2D) each
# frame, measured only while FfccRenderTiming is set (the Performance log); the runtime hands it on (Frame::render_ms).
ffcc_patch(gpu_src GPU.cpp "#include <string.h>\n" "#include <string.h>\n#include <chrono> // ffcc patch\n")
ffcc_patch(gpu_src GPU.cpp "namespace melonDS\n{\n"
  "namespace melonDS\n{\nlong long FfccRenderNs = 0; // ffcc patch: renderer CPU time (ns) since the runtime last took it\nint FfccRenderTiming = 0;\nstruct FfccRenderTimer\n{\n    long long t0 = FfccRenderTiming ? (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() : 0;\n    ~FfccRenderTimer() { if (t0) FfccRenderNs += (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count() - t0; }\n};\n")
ffcc_patch(gpu_src GPU.cpp "            Rend->DrawScanline(line);\n" "            { FfccRenderTimer ffcc_t; Rend->DrawScanline(line); }\n")
ffcc_patch(gpu_src GPU.cpp "            Rend->DrawSprites(line+1);\n" "            { FfccRenderTimer ffcc_t; Rend->DrawSprites(line+1); }\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->Start3DRendering();\n" "        { FfccRenderTimer ffcc_t; Rend->Start3DRendering(); }\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->DrawSprites(0);\n" "        { FfccRenderTimer ffcc_t; Rend->DrawSprites(0); }\n")
ffcc_patch(gpu_src GPU.cpp "    Rend->SwapBuffers();\n" "    { FfccRenderTimer ffcc_t; Rend->SwapBuffers(); }\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->Finish3DRendering();\n" "        { FfccRenderTimer ffcc_t; Rend->Finish3DRendering(); }\n")
ffcc_patch(gpu_src GPU.cpp "        Rend->VBlank();\n" "        { FfccRenderTimer ffcc_t; Rend->VBlank(); }\n")
ffcc_write_patched(gpu_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU.cpp)

set(melonDS_HOMEPAGE_URL "https://melonds.kuribo64.net")
set(melonDS_VERSION "1.1")
set(MELONDS_VERSION_SUFFIX "-ffcc")
configure_file(${MS}/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen/version.h)

add_library(melonds_core STATIC
  ${MS}/ARCodeFile.cpp ${MS}/ARDatabaseDAT.cpp ${MS}/AREngine.cpp ${MS}/ARM.cpp ${MS}/ARMInterpreter.cpp
  ${MS}/ARMInterpreter_ALU.cpp ${MS}/ARMInterpreter_Branch.cpp ${MS}/ARMInterpreter_LoadStore.cpp ${MS}/CP15.cpp
  ${MS}/CRC32.cpp ${MS}/DMA.cpp ${MS}/DMA_Timings.cpp ${MS}/DSi.cpp ${MS}/DSi_AES.cpp ${MS}/DSi_Camera.cpp
  ${MS}/DSi_DSP.cpp ${MS}/DSi_I2C.cpp ${MS}/DSi_I2S.cpp ${MS}/DSi_NAND.cpp ${MS}/DSi_NDMA.cpp ${MS}/DSi_NWifi.cpp
  ${MS}/DSi_SD.cpp ${MS}/DSi_SPI_TSC.cpp ${MS}/FATIO.cpp ${MS}/FATStorage.cpp ${MS}/GBACart.cpp
  ${MS}/GBACartMotionPak.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU.cpp ${MS}/GPU_Soft.cpp ${MS}/GPU2D.cpp ${MS}/GPU2D_Soft.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D.cpp
  ${MS}/GPU3D_Soft.cpp ${MS}/GPU3D_Texcache.cpp ${MS}/Mic.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDS.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/NDSCart.cpp ${MS}/ROMList.cpp
  ${MS}/FreeBIOS.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/RTC.cpp ${MS}/Savestate.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPI.cpp ${MS}/SPI_Firmware.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/SPU.cpp
  ${MS}/Utils.cpp ${MS}/Wifi.cpp ${MS}/WifiAP.cpp
  ${MS}/DSP_HLE/UcodeBase.cpp ${MS}/DSP_HLE/AACUcode.cpp ${MS}/DSP_HLE/G711Ucode.cpp ${MS}/DSP_HLE/GraphicsUcode.cpp
  ${MS}/NDSCart/CartCommon.cpp ${MS}/NDSCart/CartRetail.cpp ${MS}/NDSCart/CartRetailNAND.cpp
  ${MS}/NDSCart/CartRetailIR.cpp ${MS}/NDSCart/CartRetailBT.cpp ${MS}/NDSCart/CartSD.cpp
  ${MS}/NDSCart/CartHomebrew.cpp ${MS}/NDSCart/CartR4.cpp
  ${MS}/fatfs/ff.c ${MS}/fatfs/ffsystem.c ${MS}/fatfs/ffunicode.c
  ${MS}/sha1/sha1.c ${MS}/tiny-AES-c/aes.c ${MS}/xxhash/xxhash.c ${MS}/blip-buf/blip_buf.c
  # OpenGL renderers (classic and compute-shader 3D, upscaled 2D) and the GL function loader they use.
  ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU_OpenGL.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU2D_OpenGL.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_OpenGL.cpp ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/GPU3D_Compute.cpp
  ${MS}/GPU3D_TexcacheOpenGL.cpp ${MS}/OpenGLSupport.cpp ${MS}/frontend/glad/glad.c)
set_target_properties(melonds_core PROPERTIES CXX_STANDARD 17)
target_include_directories(melonds_core SYSTEM PUBLIC ${MS} ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen)
# (PlatformOGL.h's fallback for MELONDS_GL_HEADER is double-quoted, so define it as melonDS's frontend does.)
target_compile_definitions(melonds_core PUBLIC OGLRENDERER_ENABLED MELONDS_GL_HEADER=\"frontend/glad/glad.h\")

# The GL renderers' GLSL sources, embedded as C string headers (as melonDS's own OpenGL_shaders/CMakeLists.txt does).
set(MELONDS_SHADERS 2DLayerPreVS 2DLayerPreFS 2DSpritePreVS 2DSpritePreFS 2DSpriteVS 2DSpriteFS 2DCompositorVS
  2DCompositorFS FinalPassVS FinalPassFS CaptureVS CaptureFS CaptureDownscaleVS CaptureDownscaleFS 3DClearVS 3DClearFS
  3DClearBitmapVS 3DClearBitmapFS 3DRenderVS 3DRenderFS 3DFinalPassVS 3DFinalPassEdgeFS 3DFinalPassFogFS)
# Widescreen (FfccWideExtra): the 2D compositor, the sprite pass, the final pass and the display capture work on
# (256 + 2 * uExtra) pixels across for engine A. In the compositor, fTexcoord.xy is the DS pixel (x runs from -uExtra to
# 256 + uExtra - 1: the backgrounds only have 0-255) and fTexcoord.zw the pixel of the wide texture.
file(READ ${MS}/OpenGL_shaders/2DCompositorVS.glsl shader_2DCompositorVS)
string(REPLACE "\r\n" "\n" shader_2DCompositorVS "${shader_2DCompositorVS}")
ffcc_patch(shader_2DCompositorVS 2DCompositorVS.glsl "uniform int uScaleFactor;\n"
  "uniform int uScaleFactor;\nuniform int uExtra;\n")
ffcc_patch(shader_2DCompositorVS 2DCompositorVS.glsl "    fTexcoord.xy = vPosition * vec2(256, 192);\n    fTexcoord.zw = fTexcoord.xy * uScaleFactor;\n"
  "    vec2 wide = vPosition * vec2(256 + 2 * uExtra, 192);\n    fTexcoord.xy = wide - vec2(uExtra, 0);\n    fTexcoord.zw = wide * uScaleFactor;\n")
ffcc_write_patched(shader_2DCompositorVS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DCompositorVS.glsl)
file(READ ${MS}/OpenGL_shaders/2DCompositorFS.glsl shader_2DCompositorFS)
string(REPLACE "\r\n" "\n" shader_2DCompositorFS "${shader_2DCompositorFS}")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "uniform int uScaleFactor;\n"
  "uniform int uScaleFactor;\nuniform int uExtra;\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "            vec4 color = texelFetch(OBJLayerTex, ivec3(curpos * uScaleFactor, 0), 0);\n            ivec4 flags = ivec4(texelFetch(OBJLayerTex, ivec3(curpos * uScaleFactor, 1), 0) * 255.0);\n"
  "            vec4 color = texelFetch(OBJLayerTex, ivec3((curpos + ivec2(uExtra, 0)) * uScaleFactor, 0), 0);\n            ivec4 flags = ivec4(texelFetch(OBJLayerTex, ivec3((curpos + ivec2(uExtra, 0)) * uScaleFactor, 1), 0) * 255.0);\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    if (uScanline[line].MosaicSize.x > 0)\n        MosaicX = texelFetch(MosaicTex, ivec2(bgcoord.x, uScanline[line].MosaicSize.x), 0).r;\n"
  "    // (the wide sides have no background pixels, only the 3D layer and sprites)\n    bool outside = (fTexcoord.x < 0.0) || (fTexcoord.x >= 256.0);\n    if (uScanline[line].MosaicSize.x > 0 && !outside)\n        MosaicX = texelFetch(MosaicTex, ivec2(bgcoord.x, uScanline[line].MosaicSize.x), 0).r;\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    layercol[3] = BG3CalcAndFetch(bgcoord, line);\n"
  "    layercol[3] = BG3CalcAndFetch(bgcoord, line);\n    if (outside)\n    {\n        layercol[1] = vec4(0);\n        layercol[2] = vec4(0);\n        layercol[3] = vec4(0);\n        if (!uEnable3D) layercol[0] = vec4(0);\n    }\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "uniform int uExtra;\n"
  "uniform int uExtra;\nuniform vec4 uTextHud, uTextRect; // the pickup text: (anchor.xy, x offset, scale), (x0, y0, x1, y1)\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "        if (!uEnable3D) layercol[0] = vec4(0);\n    }\n"
  "        if (!uEnable3D) layercol[0] = vec4(0);\n    }\n    if (uTextRect.z > uTextRect.x)  // (the pickup text of background 2, moved like the HUD)\n    {\n        vec2 a = uTextHud.xy, o = vec2(uTextHud.z, 0);\n        vec2 lo = a + (uTextRect.xy - a) * uTextHud.w + o, hi = a + (uTextRect.zw - a) * uTextHud.w + o;\n        vec2 p = fTexcoord.xy;\n        if (all(greaterThanEqual(p, lo)) && all(lessThan(p, hi)))\n        {\n            vec2 q = a + (p - o - a) / uTextHud.w;\n            layercol[2] = BG2CalcAndFetch(vec2(q.x, fract(q.y)), clamp(int(q.y), 0, 191));\n        }\n        else if (all(greaterThanEqual(p, uTextRect.xy)) && all(lessThan(p, uTextRect.zw)))\n            layercol[2] = vec4(0);\n    }\n")
ffcc_patch(shader_2DCompositorFS 2DCompositorFS.glsl "    if (uScanline[line].MosaicSize.z > 0)\n    {\n        CalcSpriteMosaic("
  "    if (uScanline[line].MosaicSize.z > 0 && !outside)\n    {\n        CalcSpriteMosaic(")
ffcc_write_patched(shader_2DCompositorFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DCompositorFS.glsl)
file(READ ${MS}/OpenGL_shaders/2DSpriteVS.glsl shader_2DSpriteVS)
string(REPLACE "\r\n" "\n" shader_2DSpriteVS "${shader_2DSpriteVS}")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "in ivec2 vPosition;\n"
  "uniform int uExtra;\nuniform vec4 uHud[128]; // per sprite: anchor.xy, x offset, scale\nin ivec2 vPosition;\n")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "    vec2 fbsize = vec2(256, 192);\n"
  "    vec2 fbsize = vec2(256 + 2 * uExtra, 192);\n")
ffcc_patch(shader_2DSpriteVS 2DSpriteVS.glsl "    gl_Position = vec4(((vec2(vPosition) * 2) / fbsize) - 1, z, 1);\n"
  "    vec4 hud = uHud[vSpriteIndex];\n    vec2 pos = hud.xy + (vec2(vPosition) - hud.xy) * hud.w + vec2(hud.z, 0);\n    gl_Position = vec4((((pos + vec2(uExtra, 0)) * 2) / fbsize) - 1, z, 1);\n")
ffcc_write_patched(shader_2DSpriteVS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DSpriteVS.glsl)
# Mesa 20.1.0-rc3 (Switch NV120) miscompiles dynamic vector component indexing uMosaicLine[line>>2][line&0x3] on std140 ivec4 UBOs;
# Spirit Tracks leaves OAM Mosaic=1 on most sprites even when objMos=0,0, corrupting their Y coordinate unless indexed explicitly.
file(READ ${MS}/OpenGL_shaders/2DSpriteFS.glsl shader_2DSpriteFS)
string(REPLACE "\r\n" "\n" shader_2DSpriteFS "${shader_2DSpriteFS}")
ffcc_patch(shader_2DSpriteFS 2DSpriteFS.glsl "        int line = int(fPosition.y);\n        int mosline = uMosaicLine[line>>2][line&0x3];\n"
  "        int line = clamp(int(fPosition.y), 0, 191);\n        ivec4 mosvec = uMosaicLine[line >> 2];\n        int mosc = line & 3;\n        int mosline = (mosc == 0) ? mosvec.x : (mosc == 1) ? mosvec.y : (mosc == 2) ? mosvec.z : mosvec.w;\n")
ffcc_write_patched(shader_2DSpriteFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/2DSpriteFS.glsl)
file(READ ${MS}/OpenGL_shaders/FinalPassFS.glsl shader_FinalPassFS)
string(REPLACE "\r\n" "\n" shader_FinalPassFS "${shader_FinalPassFS}")
ffcc_patch(shader_FinalPassFS FinalPassFS.glsl "uniform sampler2DArray AuxInputTex;\n"
  "uniform sampler2DArray AuxInputTex;\nuniform int uExtra;\n")
ffcc_patch(shader_FinalPassFS FinalPassFS.glsl "    ivec4 col_main = ivec4(texture(MainInputTexA, fTexcoord.xy, 0) * 255.0) >> 2;\n    ivec4 col_sub = ivec4(texture(MainInputTexB, fTexcoord.xy, 0) * 255.0) >> 2;\n"
  "    // Engine A's picture fills the (wide) output; engine B's and the display modes' are 256 wide, in the middle.\n    float xs = (fTexcoord.x * (256.0 + 2.0 * uExtra) - uExtra) / 256.0;\n    bool sides = (xs < 0.0) || (xs > 1.0);\n    ivec4 col_main = ivec4(texture(MainInputTexA, fTexcoord.xy, 0) * 255.0) >> 2;\n    ivec4 col_sub = sides ? ivec4(0) : (ivec4(texture(MainInputTexB, vec2(xs, fTexcoord.y), 0) * 255.0) >> 2);\n")
ffcc_patch(shader_FinalPassFS FinalPassFS.glsl "texture(AuxInputTex, vec3(fTexcoord.xz, uAuxLayer))"
  "(sides ? vec4(0) : texture(AuxInputTex, vec3(xs, fTexcoord.z, uAuxLayer)))")
ffcc_write_patched(shader_FinalPassFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/FinalPassFS.glsl)
file(READ ${MS}/OpenGL_shaders/CaptureFS.glsl shader_CaptureFS)
string(REPLACE "\r\n" "\n" shader_CaptureFS "${shader_CaptureFS}")
ffcc_patch(shader_CaptureFS CaptureFS.glsl "uniform sampler2DArray InputTexB;\n"
  "uniform sampler2DArray InputTexB;\nuniform int uExtra;\nuniform int uInputAWidth;\n")
ffcc_patch(shader_CaptureFS CaptureFS.glsl "    if (uDstMode == 0)\n    {\n        // source A only\n"
  "    // (engine A's picture and the 3D are wide: the capture is of the middle 256 pixels; compute pads InputA width)\n    coordA.x = (coordA.x * 256.0 + float(uExtra)) / float(uInputAWidth);\n\n    if (uDstMode == 0)\n    {\n        // source A only\n")
ffcc_write_patched(shader_CaptureFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/CaptureFS.glsl)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_smooth_tex.glsl)
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/ffcc_smooth_tex.glsl ffcc_smooth_tex_body)
string(REPLACE "\r\n" "\n" ffcc_smooth_tex_body "${ffcc_smooth_tex_body}")
file(READ ${MS}/OpenGL_shaders/3DRenderFS.glsl shader_3DRenderFS)
string(REPLACE "\r\n" "\n" shader_3DRenderFS "${shader_3DRenderFS}")
ffcc_patch(shader_3DRenderFS 3DRenderFS.glsl "vec4 FinalColor()\n{\n" "${ffcc_smooth_tex_body}vec4 FinalColor()\n{\n")
ffcc_patch(shader_3DRenderFS 3DRenderFS.glsl "            tcol = vec4(texture(CurTexture, texcoord)) / vec4(63,63,63,31);\n"
  "            tcol = (uSmoothTex == 0) ? (vec4(texture(CurTexture, texcoord)) / vec4(63,63,63,31)) : SmoothTexel(texcoord);\n")
ffcc_write_patched(shader_3DRenderFS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/3DRenderFS.glsl)
# 3DRenderVS: the DS's "depth equal" test (polygon attribute bit 14) passes within a symmetric margin (0x200 in Z-buffer
# mode, 0xFF in W-buffer mode); melonDS's OpenGL renderer uses plain GL_LEQUAL ("TODO: proper 'equal' depth test!" in
# GPU3D_OpenGL.cpp). With only the bare 255/16M offset, upscaled SetupVertex XY snapping, zshift quantization, quad
# triangulation, and Mesa NV120 FP22 interpolation leave coplanar PH drop shadows fluttering past ground depth from frame
# to frame. Give W-buffer depth-equal polygons >=4x the hardware tolerance plus 0.2% proportional W headroom (clamped >= 0).
file(READ ${MS}/OpenGL_shaders/3DRenderVS.glsl shader_3DRenderVS)
string(REPLACE "\r\n" "\n" shader_3DRenderVS "${shader_3DRenderVS}")
ffcc_patch(shader_3DRenderVS 3DRenderVS.glsl "    fpos.z = (float(vPosition.z << zshift) / 8388608.0) - 1.0;\n#endif\n"
  "    fpos.z = (float(vPosition.z << zshift) / 8388608.0) - 1.0;\n#endif\n    if ((attr & 0x4000) != 0) // ffcc patch: depth-equal margin\n    {\n#ifdef WBuffer\n        fZ = max(0.0, fZ - max(1024.0 / 16777216.0, fZ * 0.002));\n#else\n        fpos.z = max(-1.0, fpos.z - max(2048.0 / 16777216.0, (fpos.z + 1.0) * 0.002));\n#endif\n    }\n")
ffcc_write_patched(shader_3DRenderVS ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/3DRenderVS.glsl)

set(melonds_shader_headers)
foreach(sh ${MELONDS_SHADERS})
  set(out ${CMAKE_CURRENT_BINARY_DIR}/melonds_gen/OpenGL_shaders/${sh}.h)
  set(in ${MS}/OpenGL_shaders/${sh}.glsl)
  if(sh MATCHES "^(2DCompositorVS|2DCompositorFS|2DSpriteVS|2DSpriteFS|FinalPassFS|CaptureFS|3DRenderVS|3DRenderFS)$")
    set(in ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/OpenGL_shaders/${sh}.glsl)
  endif()
  add_custom_command(OUTPUT ${out}
    COMMAND ${CMAKE_COMMAND} -D INPUT_FILE=${in} -D OUTPUT_FILE=${out} -D VAR_NAME=${sh}
            -P ${MELONDS_DIR}/cmake/MakeEmbed.cmake
    DEPENDS ${in} ${MELONDS_DIR}/cmake/MakeEmbed.cmake
    VERBATIM)
  list(APPEND melonds_shader_headers ${out})
endforeach()
add_custom_target(melonds_shaders DEPENDS ${melonds_shader_headers})
add_dependencies(melonds_core melonds_shaders)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
  target_compile_definitions(melonds_core PUBLIC ARCHITECTURE_x86_64=1)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64|ARM64")
  target_compile_definitions(melonds_core PUBLIC ARCHITECTURE_ARM64=1)
endif()

# ARM7 JIT (ARMJIT_A64) on Nintendo Switch: ARM9 is already recompiled C; running ARM7 through melonDS's A64 JIT
# (with FastMemory off and libnx jitCreate) cuts ARM7 overhead dramatically at stock Switch clock.
if(SWITCH)
  file(READ ${MS}/ARMJIT_Memory.cpp armjit_mem_src)
  string(REPLACE "\r\n" "\n" armjit_mem_src "${armjit_mem_src}")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "#if defined(__SWITCH__)\n// with LTO the symbols seem to be not properly overriden"
    "#if 0\n// with LTO the symbols seem to be not properly overriden")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "#else\n\nstatic struct sigaction OldSaSegv;"
    "#elif !defined(__SWITCH__)\n\nstatic struct sigaction OldSaSegv;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "    u8* dst = (u8*)(num == 0 ? FastMem9Start : FastMem7Start) + addr;\n#ifdef __SWITCH__\n    Result r = (svcMapProcessMemory(dst, envGetOwnProcessHandle(),\n        (u64)(MemoryBaseCodeMem + offset), size));\n    return R_SUCCEEDED(r);"
    "    u8* dst = (u8*)(num == 0 ? FastMem9Start : FastMem7Start) + addr;\n#ifdef __SWITCH__\n    (void)dst; (void)offset; (void)size;\n    return true;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "    u8* dst = (u8*)(num == 0 ? FastMem9Start : FastMem7Start) + addr;\n#ifdef __SWITCH__\n    Result r = svcUnmapProcessMemory(dst, envGetOwnProcessHandle(),\n        (u64)(MemoryBaseCodeMem + offset), size);\n    return R_SUCCEEDED(r);"
    "    u8* dst = (u8*)(num == 0 ? FastMem9Start : FastMem7Start) + addr;\n#ifdef __SWITCH__\n    (void)dst; (void)offset; (void)size;\n    return true;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "bool success = memory.UnmapFromRange("
    "bool success = nds.JIT.Memory.UnmapFromRange(")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "bool ARMJIT_Memory::IsFastMemSupported()\n{\n#if defined(__APPLE__) || defined(__OpenBSD__)\n    return false;"
    "bool ARMJIT_Memory::IsFastMemSupported()\n{\n#if defined(__APPLE__) || defined(__OpenBSD__) || defined(__SWITCH__)\n    PageSize = RegularPageSize;\n    PageShift = 12;\n    return false;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "    if (!virtualAlloc2Ptr)\n    {\n        Log(LogLevel::Error, \"Could not load new Windows virtual memory functions, fast memory is disabled.\\n\");\n    }\n#else\n    struct sigaction sa;"
    "    if (!virtualAlloc2Ptr)\n    {\n        Log(LogLevel::Error, \"Could not load new Windows virtual memory functions, fast memory is disabled.\\n\");\n    }\n#elif !defined(__SWITCH__)\n    struct sigaction sa;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "    if (KernelBaseDll)\n    {\n        FreeLibrary(KernelBaseDll);\n        KernelBaseDll = nullptr;\n    }\n#else\n    sigaction(SIGSEGV, &OldSaSegv, nullptr);"
    "    if (KernelBaseDll)\n    {\n        FreeLibrary(KernelBaseDll);\n        KernelBaseDll = nullptr;\n    }\n#elif !defined(__SWITCH__)\n    sigaction(SIGSEGV, &OldSaSegv, nullptr);")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "ARMJIT_Memory::ARMJIT_Memory(melonDS::NDS& nds) : NDS(nds)\n{\n    ARMJIT_Global::Init();\n#if defined(__SWITCH__)\n    MemoryBase = (u8*)aligned_alloc(0x1000, MemoryTotalSize);\n    virtmemLock();\n    MemoryBaseCodeMem = (u8*)virtmemFindCodeMemory(MemoryTotalSize, 0x1000);\n\n    bool succeded = R_SUCCEEDED(svcMapProcessCodeMemory(envGetOwnProcessHandle(), (u64)MemoryBaseCodeMem,\n        (u64)MemoryBase, MemoryTotalSize));\n    assert(succeded);\n    succeded = R_SUCCEEDED(svcSetProcessMemoryPermission(envGetOwnProcessHandle(), (u64)MemoryBaseCodeMem,\n        MemoryTotalSize, Perm_Rw));\n    assert(succeded);\n\n    // 8 GB of address space, just don't ask...\n    FastMem9Start = virtmemFindAslr(AddrSpaceSize, 0x1000);\n    assert(FastMem9Start);\n    FastMem7Start = virtmemFindAslr(AddrSpaceSize, 0x1000);\n    assert(FastMem7Start);\n\n    FastMem9Reservation = virtmemAddReservation(FastMem9Start, AddrSpaceSize);\n    FastMem7Reservation = virtmemAddReservation(FastMem7Start, AddrSpaceSize);\n    virtmemUnlock();\n\n    u8* basePtr = MemoryBaseCodeMem;"
    "ARMJIT_Memory::ARMJIT_Memory(melonDS::NDS& nds) : NDS(nds)\n{\n#ifndef __SWITCH__\n    ARMJIT_Global::Init();\n#endif\n#if defined(__SWITCH__)\n    MemoryBase = new u8[MemoryTotalSize]();\n    MemoryBaseCodeMem = nullptr;\n    FastMem9Start = nullptr;\n    FastMem7Start = nullptr;\n    return;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "#if defined(__SWITCH__)\n    virtmemLock();\n    if (FastMem9Reservation)\n        virtmemRemoveReservation(FastMem9Reservation);\n\n    if (FastMem7Reservation)\n        virtmemRemoveReservation(FastMem7Reservation);\n\n    FastMem9Reservation = nullptr;\n    FastMem7Reservation = nullptr;\n    virtmemUnlock();\n\n    svcUnmapProcessCodeMemory(envGetOwnProcessHandle(), (u64)MemoryBaseCodeMem, (u64)MemoryBase, MemoryTotalSize);\n    free(MemoryBase);\n    MemoryBase = nullptr;"
    "#if defined(__SWITCH__)\n    delete[] MemoryBase;\n    MemoryBase = nullptr;")
  ffcc_patch(armjit_mem_src ARMJIT_Memory.cpp "#endif\n\n    ARMJIT_Global::DeInit();\n}"
    "#endif\n\n#ifndef __SWITCH__\n    ARMJIT_Global::DeInit();\n#endif\n}")
  ffcc_write_patched(armjit_mem_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT_Memory.cpp)

  file(READ ${MS}/ARMJIT_A64/ARMJIT_Compiler.cpp armjit_comp_src)
  string(REPLACE "\r\n" "\n" armjit_comp_src "${armjit_comp_src}")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "#include \"ARMJIT_Compiler.h\""
    "#include \"ARMJIT_A64/ARMJIT_Compiler.h\"")
  string(REPLACE "\"../" "\"" armjit_comp_src "${armjit_comp_src}")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "#include <stdlib.h>\n"
    "#include <stdlib.h>\n#ifdef __SWITCH__\n#include <switch.h>\n#endif\n")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "namespace melonDS\n{\n"
    "namespace melonDS\n{\n#ifdef __SWITCH__\nJit FfccSwitchJit = {};\nbool FfccSwitchJitOk = false;\nvoid FfccSwitchJitWrite() noexcept { if (FfccSwitchJitOk) jitTransitionToWritable(&FfccSwitchJit); }\nvoid FfccSwitchJitExec() noexcept { if (FfccSwitchJitOk) jitTransitionToExecutable(&FfccSwitchJit); }\n#endif\n")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "#ifdef __SWITCH__\n    JitRWBase = aligned_alloc(0x1000, JitMemSize);\n\n    JitRXStart = (u8*)&__start__ - JitMemSize - 0x1000;\n    virtmemLock();\n    JitRWStart = virtmemFindAslr(JitMemSize, 0x1000);\n    MemoryInfo info = {0};\n    u32 pageInfo = {0};\n    int i = 0;\n    while (JitRXStart != NULL)\n    {\n        svcQueryMemory(&info, &pageInfo, (u64)JitRXStart);\n        if (info.type != MemType_Unmapped)\n            JitRXStart = (void*)((u8*)info.addr - JitMemSize - 0x1000);\n        else\n            break;\n        if (i++ > 8)\n        {\n            Log(LogLevel::Error, \"couldn't find unmapped place for jit memory\\n\");\n            JitRXStart = NULL;\n        }\n    }\n\n    assert(JitRXStart != NULL);\n\n    bool succeded = R_SUCCEEDED(svcMapProcessCodeMemory(envGetOwnProcessHandle(), (u64)JitRXStart, (u64)JitRWBase, JitMemSize));\n    assert(succeded);\n    succeded = R_SUCCEEDED(svcSetProcessMemoryPermission(envGetOwnProcessHandle(), (u64)JitRXStart, JitMemSize, Perm_Rx));\n    assert(succeded);\n    succeded = R_SUCCEEDED(svcMapProcessMemory(JitRWStart, envGetOwnProcessHandle(), (u64)JitRXStart, JitMemSize));\n    assert(succeded);\n\n    virtmemUnlock();\n\n    SetCodeBase((u8*)JitRWStart, (u8*)JitRXStart);\n    JitMemMainSize = JitMemSize;\n#else"
    "#ifdef __SWITCH__\n    constexpr size_t JitSize = 1024 * 1024 * 16;\n    if (!FfccSwitchJitOk) {\n        Result rc = jitCreate(&FfccSwitchJit, JitSize);\n        FfccSwitchJitOk = R_SUCCEEDED(rc);\n    }\n    if (FfccSwitchJitOk) {\n        jitTransitionToWritable(&FfccSwitchJit);\n        SetCodeBase((u8*)FfccSwitchJit.rw_addr, (u8*)FfccSwitchJit.rx_addr);\n        JitMemMainSize = JitSize;\n    } else {\n        static u8 dummy_jit[1024 * 1024 * 20];\n        SetCodeBase(dummy_jit, dummy_jit);\n        JitMemMainSize = sizeof(dummy_jit);\n    }\n#else")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "    SetCodeBase((u8*)GetRWPtr(), (u8*)GetRXPtr());\n}\n"
    "    SetCodeBase((u8*)GetRWPtr(), (u8*)GetRXPtr());\n#ifdef __SWITCH__\n    FfccSwitchJitExec();\n#endif\n}\n")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "#ifdef __SWITCH__\n    if (JitRWStart != NULL)\n    {\n        bool succeded = R_SUCCEEDED(svcUnmapProcessMemory(JitRWStart, envGetOwnProcessHandle(), (u64)JitRXStart, JitMemSize));\n        assert(succeded);\n        succeded = R_SUCCEEDED(svcUnmapProcessCodeMemory(envGetOwnProcessHandle(), (u64)JitRXStart, (u64)JitRWBase, JitMemSize));\n        assert(succeded);\n        free(JitRWBase);\n    }\n#endif\n\n    ARMJIT_Global::FreeCodeMem(CodeMemBase);\n    ARMJIT_Global::DeInit();\n}"
    "#ifdef __SWITCH__\n    if (FfccSwitchJitOk) {\n        jitClose(&FfccSwitchJit);\n        FfccSwitchJitOk = false;\n    }\n#else\n    ARMJIT_Global::FreeCodeMem(CodeMemBase);\n    ARMJIT_Global::DeInit();\n#endif\n}")
  ffcc_patch(armjit_comp_src ARMJIT_Compiler.cpp "    if (hasMemInstr)\n        MOVP2R(RMemBase, Num == 0 ? NDS.JIT.Memory.FastMem9Start : NDS.JIT.Memory.FastMem7Start);\n"
    "    if (hasMemInstr)\n    {\n#ifdef __SWITCH__\n        if (!NDS.JIT.FastMemoryEnabled() && Num == 1 && NDS.ConsoleType == 0)\n            MOVP2R(RMemBase, NDS.ARM7WRAM);\n        else\n            MOVP2R(RMemBase, Num == 0 ? NDS.JIT.Memory.FastMem9Start : NDS.JIT.Memory.FastMem7Start);\n#else\n        MOVP2R(RMemBase, Num == 0 ? NDS.JIT.Memory.FastMem9Start : NDS.JIT.Memory.FastMem7Start);\n#endif\n    }\n")
  ffcc_write_patched(armjit_comp_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT_Compiler.cpp)

  file(READ ${MS}/ARMJIT_A64/ARMJIT_LoadStore.cpp armjit_ls_src)
  string(REPLACE "\r\n" "\n" armjit_ls_src "${armjit_ls_src}")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "#include \"ARMJIT_Compiler.h\"\n"
    "#include \"ARMJIT_A64/ARMJIT_Compiler.h\"\n")
  string(REPLACE "#include \"../" "#include \"" armjit_ls_src "${armjit_ls_src}")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "#include \"NDS.h\"\n"
    "#include \"NDS.h\"\n#include <cstddef>\n")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "    else\n    {\n        void* func = NULL;\n"
    "    else\n    {\n#ifdef __SWITCH__\n        bool ffcc_fast_handled = false;\n        bool ffcc_have_fallback = false;\n        FixupBranch ffcc_dones[4]{}, ffcc_slows[4]{};\n        int ffcc_num_dones = 0, ffcc_num_slows = 0;\n        if (Num == 1 && NDS.ConsoleType == 0)\n        {\n            static_assert(sizeof(AddressRange) == 16 && offsetof(AddressRange, Code) == 12, \"AddressRange layout mismatch\");\n            const bool isStore = (flags & memop_Store) != 0;\n            const bool signExt = (flags & memop_SignExtend) != 0;\n            auto emitCodeIndexCheckDynamic = [&](AddressRange* codeIdx) -> FixupBranch {\n                MOVP2R(X2, codeIdx);\n                LSR(W5, W1, 9);\n                LSL(X5, X5, 4);\n                ADD(X5, X2, X5);\n                LDR(INDEX_UNSIGNED, W5, X5, offsetof(AddressRange, Code));\n                return CBNZ(W5);\n            };\n            auto emitCodeIndexCheckStatic = [&](AddressRange* codeIdx, u32 off) -> FixupBranch {\n                MOVP2R(X2, &codeIdx[off >> 9]);\n                LDR(INDEX_UNSIGNED, W5, X2, offsetof(AddressRange, Code));\n                return CBNZ(W5);\n            };\n            auto emitSwramCodeIndexCheck = [&]() -> FixupBranch {\n                MOVP2R(X2, NDS.SharedWRAM);\n                SUB(X5, X3, X2);\n                ADD(X5, X5, X1);\n                MOVP2R(X2, NDS.JIT.CodeIndexSWRAM);\n                LSR(W5, W5, 9);\n                LSL(X5, X5, 4);\n                ADD(X5, X2, X5);\n                LDR(INDEX_UNSIGNED, W5, X5, offsetof(AddressRange, Code));\n                return CBNZ(W5);\n            };\n\n            if (addrIsStatic)\n            {\n                if ((staticAddress & 0xFF800000) == 0x03800000)\n                {\n                    const u32 off = staticAddress & (NDS.ARM7WRAMSize - 1) & addressMask;\n                    if (!isStore)\n                    {\n                        MOVI2R(W1, off);\n                        LDRGeneric(size, signExt, rdMapped, X1, RMemBase);\n                        if (size == 32 && (staticAddress & 3))\n                            ROR(rdMapped, rdMapped, (staticAddress & 3) << 3);\n                        ffcc_fast_handled = true;\n                    }\n                    else\n                    {\n                        ffcc_slows[ffcc_num_slows++] = emitCodeIndexCheckStatic(NDS.JIT.CodeIndexARM7WRAM, off);\n                        MOVI2R(W1, off);\n                        STRGeneric(size, rdMapped, X1, RMemBase);\n                        ffcc_dones[ffcc_num_dones++] = B();\n                        ffcc_have_fallback = true;\n                    }\n                }\n                else if ((staticAddress & 0xFF000000) == 0x02000000)\n                {\n                    const u32 off = staticAddress & NDS.MainRAMMask & addressMask;\n                    if (!isStore)\n                    {\n                        MOVP2R(X2, NDS.MainRAM);\n                        MOVI2R(W1, off);\n                        LDRGeneric(size, signExt, rdMapped, X1, X2);\n                        if (size == 32 && (staticAddress & 3))\n                            ROR(rdMapped, rdMapped, (staticAddress & 3) << 3);\n                        ffcc_fast_handled = true;\n                    }\n                    else\n                    {\n                        ffcc_slows[ffcc_num_slows++] = emitCodeIndexCheckStatic(NDS.JIT.CodeIndexMainRAM, off);\n                        MOVP2R(X2, NDS.MainRAM);\n                        MOVI2R(W1, off);\n                        STRGeneric(size, rdMapped, X1, X2);\n                        ffcc_dones[ffcc_num_dones++] = B();\n                        ffcc_have_fallback = true;\n                    }\n                }\n                else if ((staticAddress & 0xFF800000) == 0x03000000)\n                {\n                    const u32 off7 = staticAddress & (NDS.ARM7WRAMSize - 1) & addressMask;\n                    MOVP2R(X2, &NDS.SWRAM_ARM7);\n                    LDR(INDEX_UNSIGNED, X3, X2, offsetof(MemRegion, Mem));\n                    FixupBranch swramNull = CBZ(X3);\n                    LDR(INDEX_UNSIGNED, W5, X2, offsetof(MemRegion, Mask));\n                    MOVI2R(W1, staticAddress & addressMask);\n                    AND(W1, W1, W5);\n                    if (!isStore)\n                    {\n                        LDRGeneric(size, signExt, rdMapped, X1, X3);\n                        if (size == 32 && (staticAddress & 3))\n                            ROR(rdMapped, rdMapped, (staticAddress & 3) << 3);\n                        ffcc_dones[ffcc_num_dones++] = B();\n\n                        SetJumpTarget(swramNull);\n                        MOVI2R(W1, off7);\n                        LDRGeneric(size, signExt, rdMapped, X1, RMemBase);\n                        if (size == 32 && (staticAddress & 3))\n                            ROR(rdMapped, rdMapped, (staticAddress & 3) << 3);\n                        ffcc_fast_handled = true;\n                    }\n                    else\n                    {\n                        ffcc_slows[ffcc_num_slows++] = emitSwramCodeIndexCheck();\n                        STRGeneric(size, rdMapped, X1, X3);\n                        ffcc_dones[ffcc_num_dones++] = B();\n\n                        SetJumpTarget(swramNull);\n                        ffcc_slows[ffcc_num_slows++] = emitCodeIndexCheckStatic(NDS.JIT.CodeIndexARM7WRAM, off7);\n                        MOVI2R(W1, off7);\n                        STRGeneric(size, rdMapped, X1, RMemBase);\n                        ffcc_dones[ffcc_num_dones++] = B();\n                        ffcc_have_fallback = true;\n                    }\n                }\n            }\n            else\n            {\n                LSR(W1, W0, 23);\n                CMP(W1, 7);\n                FixupBranch isWram = B(CC_EQ);\n                CMP(W1, 6);\n                FixupBranch notSwram = B(CC_NEQ);\n\n                MOVP2R(X2, &NDS.SWRAM_ARM7);\n                LDR(INDEX_UNSIGNED, X3, X2, offsetof(MemRegion, Mem));\n                FixupBranch swramNull = CBZ(X3);\n                LDR(INDEX_UNSIGNED, W5, X2, offsetof(MemRegion, Mask));\n                AND(W1, W0, W5);\n                if (size > 8)\n                    ANDI2R(W1, W1, addressMask, W2);\n                if (!isStore)\n                {\n                    LDRGeneric(size, signExt, rdMapped, X1, X3);\n                    if (size == 32)\n                    {\n                        UBFIZ(W1, W0, 3, 2);\n                        RORV(rdMapped, rdMapped, W1);\n                    }\n                }\n                else\n                {\n                    ffcc_slows[ffcc_num_slows++] = emitSwramCodeIndexCheck();\n                    STRGeneric(size, rdMapped, X1, X3);\n                }\n                ffcc_dones[ffcc_num_dones++] = B();\n\n                SetJumpTarget(notSwram);\n                LSR(W1, W0, 24);\n                CMP(W1, 2);\n                FixupBranch notMain = B(CC_NEQ);\n                ANDI2R(W1, W0, NDS.MainRAMMask & addressMask, W2);\n                if (!isStore)\n                {\n                    MOVP2R(X2, NDS.MainRAM);\n                    LDRGeneric(size, signExt, rdMapped, X1, X2);\n                    if (size == 32)\n                    {\n                        UBFIZ(W1, W0, 3, 2);\n                        RORV(rdMapped, rdMapped, W1);\n                    }\n                }\n                else\n                {\n                    ffcc_slows[ffcc_num_slows++] = emitCodeIndexCheckDynamic(NDS.JIT.CodeIndexMainRAM);\n                    MOVP2R(X2, NDS.MainRAM);\n                    STRGeneric(size, rdMapped, X1, X2);\n                }\n                ffcc_dones[ffcc_num_dones++] = B();\n\n                SetJumpTarget(isWram);\n                SetJumpTarget(swramNull);\n                ANDI2R(W1, W0, (NDS.ARM7WRAMSize - 1) & addressMask, W2);\n                if (!isStore)\n                {\n                    LDRGeneric(size, signExt, rdMapped, X1, RMemBase);\n                    if (size == 32)\n                    {\n                        UBFIZ(W1, W0, 3, 2);\n                        RORV(rdMapped, rdMapped, W1);\n                    }\n                }\n                else\n                {\n                    ffcc_slows[ffcc_num_slows++] = emitCodeIndexCheckDynamic(NDS.JIT.CodeIndexARM7WRAM);\n                    STRGeneric(size, rdMapped, X1, RMemBase);\n                }\n                ffcc_dones[ffcc_num_dones++] = B();\n\n                SetJumpTarget(notMain);\n                ffcc_have_fallback = true;\n            }\n            for (int i = 0; i < ffcc_num_slows; i++)\n                SetJumpTarget(ffcc_slows[i]);\n        }\n        if (!ffcc_fast_handled)\n        {\n#endif\n        void* func = NULL;\n")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "            if (!(flags & memop_Store))\n            {\n                if (size == 32)\n                    MOV(rdMapped, W0);\n                else if (flags & memop_SignExtend)\n                    SBFX(rdMapped, W0, 0, size);\n                else\n                    UBFX(rdMapped, W0, 0, size);\n            }\n        }\n    }\n\n    if (CurInstr.Info.Branches())\n"
    "            if (!(flags & memop_Store))\n            {\n                if (size == 32)\n                    MOV(rdMapped, W0);\n                else if (flags & memop_SignExtend)\n                    SBFX(rdMapped, W0, 0, size);\n                else\n                    UBFX(rdMapped, W0, 0, size);\n            }\n        }\n#ifdef __SWITCH__\n        }\n        for (int i = 0; i < ffcc_num_dones; i++)\n            SetJumpTarget(ffcc_dones[i]);\n#endif\n    }\n\n    if (CurInstr.Info.Branches())\n")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "        PushRegs(false, false);\n"
    "#ifdef __SWITCH__\n        PushRegs(false, false, !ffcc_have_fallback);\n#else\n        PushRegs(false, false);\n#endif\n")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "    PushRegs(false, false, !compileFastPath);\n\n    ADD(X1, SP, 0);\n    MOVI2R(W2, regsCount);\n"
    "#ifdef __SWITCH__\n    FixupBranch ffcc_blk_dones[4]{}, ffcc_blk_slows[8]{};\n    int ffcc_blk_ndones = 0, ffcc_blk_nslows = 0;\n    if (!compileFastPath && Num == 1 && NDS.ConsoleType == 0)\n    {\n        auto emitBlkCopy = [&]() {\n            int k = 0;\n            for (; k + 1 < regsCount; k += 2)\n            {\n                if (store)\n                {\n                    LDP(INDEX_SIGNED, X4, X5, SP, k * 8);\n                    STP(INDEX_SIGNED, W4, W5, X3, k * 4);\n                }\n                else\n                {\n                    LDP(INDEX_SIGNED, W4, W5, X3, k * 4);\n                    STP(INDEX_SIGNED, X4, X5, SP, k * 8);\n                }\n            }\n            if (k < regsCount)\n            {\n                if (store)\n                {\n                    LDR(INDEX_UNSIGNED, W4, SP, k * 8);\n                    STR(INDEX_UNSIGNED, W4, X3, k * 4);\n                }\n                else\n                {\n                    LDR(INDEX_UNSIGNED, W4, X3, k * 4);\n                    STR(INDEX_UNSIGNED, X4, SP, k * 8);\n                }\n            }\n        };\n        auto emitBlkCodeCheck = [&](AddressRange* codeIdx, ARM64Reg offReg) {\n            MOVP2R(X2, codeIdx);\n            LSR(W5, offReg, 9);\n            LSL(X5, X5, 4);\n            ADD(X5, X2, X5);\n            LDR(INDEX_UNSIGNED, W5, X5, offsetof(AddressRange, Code));\n            ADD(W4, offReg, (regsCount - 1) * 4);\n            LSR(W4, W4, 9);\n            LSL(X4, X4, 4);\n            ADD(X4, X2, X4);\n            LDR(INDEX_UNSIGNED, W4, X4, offsetof(AddressRange, Code));\n            ORR(W5, W5, W4);\n            ffcc_blk_slows[ffcc_blk_nslows++] = CBNZ(W5);\n        };\n\n        LSR(W1, W0, 23);\n        CMP(W1, 7);\n        FixupBranch isWram = B(CC_EQ);\n        CMP(W1, 6);\n        FixupBranch notSwram = B(CC_NEQ);\n\n        MOVP2R(X2, &NDS.SWRAM_ARM7);\n        LDR(INDEX_UNSIGNED, X3, X2, offsetof(MemRegion, Mem));\n        FixupBranch swramNull = CBZ(X3);\n        LDR(INDEX_UNSIGNED, W5, X2, offsetof(MemRegion, Mask));\n        AND(W1, W0, W5);\n        ANDI2R(W1, W1, ~(u32)3, W4);\n        ADD(W4, W1, (regsCount - 1) * 4);\n        CMP(W4, W5);\n        ffcc_blk_slows[ffcc_blk_nslows++] = B(CC_HI);\n        if (store)\n        {\n            MOVP2R(X2, NDS.SharedWRAM);\n            SUB(X4, X3, X2);\n            ADD(X4, X4, X1);\n            emitBlkCodeCheck(NDS.JIT.CodeIndexSWRAM, W4);\n        }\n        ADD(X3, X3, X1);\n        emitBlkCopy();\n        ffcc_blk_dones[ffcc_blk_ndones++] = B();\n\n        SetJumpTarget(notSwram);\n        LSR(W1, W0, 24);\n        CMP(W1, 2);\n        ffcc_blk_slows[ffcc_blk_nslows++] = B(CC_NEQ);\n        ANDI2R(W1, W0, NDS.MainRAMMask & ~(u32)3, W5);\n        CMPI2R(W1, (NDS.MainRAMMask + 1) - regsCount * 4, W5);\n        ffcc_blk_slows[ffcc_blk_nslows++] = B(CC_HI);\n        if (store)\n            emitBlkCodeCheck(NDS.JIT.CodeIndexMainRAM, W1);\n        MOVP2R(X3, NDS.MainRAM);\n        ADD(X3, X3, X1);\n        emitBlkCopy();\n        ffcc_blk_dones[ffcc_blk_ndones++] = B();\n\n        SetJumpTarget(isWram);\n        SetJumpTarget(swramNull);\n        ANDI2R(W1, W0, (NDS.ARM7WRAMSize - 1) & ~(u32)3, W5);\n        CMPI2R(W1, NDS.ARM7WRAMSize - regsCount * 4, W5);\n        ffcc_blk_slows[ffcc_blk_nslows++] = B(CC_HI);\n        if (store)\n            emitBlkCodeCheck(NDS.JIT.CodeIndexARM7WRAM, W1);\n        ADD(X3, RMemBase, X1);\n        emitBlkCopy();\n        ffcc_blk_dones[ffcc_blk_ndones++] = B();\n\n        for (int i = 0; i < ffcc_blk_nslows; i++)\n            SetJumpTarget(ffcc_blk_slows[i]);\n    }\n    PushRegs(false, false, !compileFastPath && !(Num == 1 && NDS.ConsoleType == 0));\n#else\n    PushRegs(false, false, !compileFastPath);\n#endif\n\n    ADD(X1, SP, 0);\n    MOVI2R(W2, regsCount);\n")
  ffcc_patch(armjit_ls_src ARMJIT_LoadStore.cpp "    PopRegs(false, false);\n\n    if (!store)\n"
    "    PopRegs(false, false);\n#ifdef __SWITCH__\n    for (int i = 0; i < ffcc_blk_ndones; i++)\n        SetJumpTarget(ffcc_blk_dones[i]);\n#endif\n\n    if (!store)\n")
  ffcc_write_patched(armjit_ls_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT_LoadStore.cpp)

  file(READ ${MS}/ARMJIT.cpp armjit_src)
  string(REPLACE "\r\n" "\n" armjit_src "${armjit_src}")
  ffcc_patch(armjit_src ARMJIT.cpp "namespace melonDS\n{\n"
    "namespace melonDS\n{\n#ifdef __SWITCH__\nextern void FfccSwitchJitWrite() noexcept;\nextern void FfccSwitchJitExec() noexcept;\n#endif\n")
  ffcc_patch(armjit_src ARMJIT.cpp "template <typename T, int ConsoleType>\nT SlowRead7(u32 addr)\n{\n    u32 offset = addr & 0x3;\n    addr &= ~(sizeof(T) - 1);\n\n    T val;\n    if (std::is_same<T, u32>::value)\n        val = NDS::Current->ARM7Read32(addr);\n    else if (std::is_same<T, u16>::value)\n        val = NDS::Current->ARM7Read16(addr);\n    else\n        val = NDS::Current->ARM7Read8(addr);\n\n    if (std::is_same<T, u32>::value)\n        return ROR(val, offset << 3);\n    else\n        return val;\n}"
    "template <typename T, int ConsoleType>\nT SlowRead7(u32 addr)\n{\n    u32 offset = addr & 0x3;\n    addr &= ~(sizeof(T) - 1);\n\n    T val;\n    NDS* nds = NDS::Current;\n    if (ConsoleType == 0 && (addr & 0xFF800000) == 0x03800000)\n        val = *(T*)&nds->ARM7WRAM[addr & (nds->ARM7WRAMSize - 1)];\n    else if (ConsoleType == 0 && (addr & 0xFF000000) == 0x02000000)\n        val = *(T*)&nds->MainRAM[addr & nds->MainRAMMask];\n    else if (ConsoleType == 0 && (addr & 0xFF800000) == 0x03000000)\n        val = nds->SWRAM_ARM7.Mem ? *(T*)&nds->SWRAM_ARM7.Mem[addr & nds->SWRAM_ARM7.Mask] : *(T*)&nds->ARM7WRAM[addr & (nds->ARM7WRAMSize - 1)];\n    else if (std::is_same<T, u32>::value)\n        val = nds->ARM7Read32(addr);\n    else if (std::is_same<T, u16>::value)\n        val = nds->ARM7Read16(addr);\n    else\n        val = nds->ARM7Read8(addr);\n\n    if (std::is_same<T, u32>::value)\n        return ROR(val, offset << 3);\n    else\n        return val;\n}")
  ffcc_patch(armjit_src ARMJIT.cpp "template <typename T, int ConsoleType>\nvoid SlowWrite7(u32 addr, u32 val)\n{\n    addr &= ~(sizeof(T) - 1);\n\n    if (std::is_same<T, u32>::value)\n        NDS::Current->ARM7Write32(addr, val);\n    else if (std::is_same<T, u16>::value)\n        NDS::Current->ARM7Write16(addr, val);\n    else\n        NDS::Current->ARM7Write8(addr, val);\n}"
    "template <typename T, int ConsoleType>\nvoid SlowWrite7(u32 addr, u32 val)\n{\n    addr &= ~(sizeof(T) - 1);\n    NDS* nds = NDS::Current;\n    if (ConsoleType == 0 && (addr & 0xFF800000) == 0x03800000) {\n        nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_WRAM7>(addr);\n        *(T*)&nds->ARM7WRAM[addr & (nds->ARM7WRAMSize - 1)] = val;\n    } else if (ConsoleType == 0 && (addr & 0xFF000000) == 0x02000000) {\n        nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_MainRAM>(addr);\n        *(T*)&nds->MainRAM[addr & nds->MainRAMMask] = val;\n    } else if (ConsoleType == 0 && (addr & 0xFF800000) == 0x03000000) {\n        if (nds->SWRAM_ARM7.Mem) {\n            nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_SharedWRAM>(addr);\n            *(T*)&nds->SWRAM_ARM7.Mem[addr & nds->SWRAM_ARM7.Mask] = val;\n        } else {\n            nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_WRAM7>(addr);\n            *(T*)&nds->ARM7WRAM[addr & (nds->ARM7WRAMSize - 1)] = val;\n        }\n    } else if (std::is_same<T, u32>::value) {\n        nds->ARM7Write32(addr, val);\n    } else if (std::is_same<T, u16>::value) {\n        nds->ARM7Write16(addr, val);\n    } else {\n        nds->ARM7Write8(addr, val);\n    }\n}")
  ffcc_patch(armjit_src ARMJIT.cpp "template <bool Write, int ConsoleType>\nvoid SlowBlockTransfer7(u32 addr, u64* data, u32 num)\n{\n    addr &= ~0x3;\n    for (u32 i = 0; i < num; i++)\n    {\n        if (Write)\n            SlowWrite7<u32, ConsoleType>(addr, data[i]);\n        else\n            data[i] = SlowRead7<u32, ConsoleType>(addr);\n        addr += 4;\n    }\n}"
    "template <bool Write, int ConsoleType>\nvoid SlowBlockTransfer7(u32 addr, u64* data, u32 num)\n{\n    addr &= ~0x3;\n    NDS* nds = NDS::Current;\n    if (ConsoleType == 0 && (addr & 0xFF800000) == 0x03800000 && ((addr & 0x7FFFFF) + (num << 2)) <= 0x800000) {\n        u8* ram = nds->ARM7WRAM;\n        const u32 mask = nds->ARM7WRAMSize - 1;\n        for (u32 i = 0; i < num; i++, addr += 4) {\n            if (Write) { nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_WRAM7>(addr); *(u32*)&ram[addr & mask] = (u32)data[i]; }\n            else { data[i] = *(u32*)&ram[addr & mask]; }\n        }\n        return;\n    }\n    if (ConsoleType == 0 && (addr & 0xFF000000) == 0x02000000 && ((addr & 0xFFFFFF) + (num << 2)) <= 0x1000000) {\n        u8* ram = nds->MainRAM;\n        const u32 mask = nds->MainRAMMask;\n        for (u32 i = 0; i < num; i++, addr += 4) {\n            if (Write) { nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_MainRAM>(addr); *(u32*)&ram[addr & mask] = (u32)data[i]; }\n            else { data[i] = *(u32*)&ram[addr & mask]; }\n        }\n        return;\n    }\n    if (ConsoleType == 0 && (addr & 0xFF800000) == 0x03000000 && ((addr & 0x7FFFFF) + (num << 2)) <= 0x800000) {\n        if (nds->SWRAM_ARM7.Mem) {\n            u8* ram = nds->SWRAM_ARM7.Mem;\n            const u32 mask = nds->SWRAM_ARM7.Mask;\n            for (u32 i = 0; i < num; i++, addr += 4) {\n                if (Write) { nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_SharedWRAM>(addr); *(u32*)&ram[addr & mask] = (u32)data[i]; }\n                else { data[i] = *(u32*)&ram[addr & mask]; }\n            }\n        } else {\n            u8* ram = nds->ARM7WRAM;\n            const u32 mask = nds->ARM7WRAMSize - 1;\n            for (u32 i = 0; i < num; i++, addr += 4) {\n                if (Write) { nds->JIT.CheckAndInvalidate<1, ARMJIT_Memory::memregion_WRAM7>(addr); *(u32*)&ram[addr & mask] = (u32)data[i]; }\n                else { data[i] = *(u32*)&ram[addr & mask]; }\n            }\n        }\n        return;\n    }\n    for (u32 i = 0; i < num; i++)\n    {\n        if (Write)\n            SlowWrite7<u32, ConsoleType>(addr, data[i]);\n        else\n            data[i] = SlowRead7<u32, ConsoleType>(addr);\n        addr += 4;\n    }\n}")
  ffcc_patch(armjit_src ARMJIT.cpp "void ARMJIT::Reset() noexcept\n{\n    JitEnableWrite();\n    ResetBlockCache();\n\n    Memory.Reset();\n}"
    "void ARMJIT::Reset() noexcept\n{\n    JitEnableWrite();\n    ResetBlockCache();\n    JitEnableExecute();\n\n    Memory.Reset();\n}")
  ffcc_patch(armjit_src ARMJIT.cpp "void ARMJIT::JitEnableWrite() noexcept\n{\n    #if defined(__APPLE__) && defined(__aarch64__)"
    "void ARMJIT::JitEnableWrite() noexcept\n{\n    #ifdef __SWITCH__\n        FfccSwitchJitWrite();\n    #elif defined(__APPLE__) && defined(__aarch64__)")
  ffcc_patch(armjit_src ARMJIT.cpp "void ARMJIT::JitEnableExecute() noexcept\n{\n    #if defined(__APPLE__) && defined(__aarch64__)"
    "void ARMJIT::JitEnableExecute() noexcept\n{\n    #ifdef __SWITCH__\n        FfccSwitchJitExec();\n    #elif defined(__APPLE__) && defined(__aarch64__)")
  ffcc_write_patched(armjit_src ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT.cpp)

  target_sources(melonds_core PRIVATE
    ${MS}/ARM_InstrInfo.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT_Memory.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT_Compiler.cpp
    ${MS}/ARMJIT_A64/ARMJIT_ALU.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/melonds_patched/ARMJIT_LoadStore.cpp
    ${MS}/ARMJIT_A64/ARMJIT_Branch.cpp
    ${MS}/ARMJIT_A64/ARMJIT_Linkage.S
    ${MS}/dolphin/CommonFuncs.cpp
    ${MS}/dolphin/Arm64Emitter.cpp
    ${MS}/dolphin/MathUtil.cpp)
  target_compile_definitions(melonds_core PUBLIC JIT_ENABLED=1)
endif()

# DSi DSP interpreter (unused by NDS games, but referenced by the DSi code that NDS.cpp links against).
add_library(melonds_teakra STATIC
  ${MS}/teakra/src/ahbm.cpp ${MS}/teakra/src/apbp.cpp ${MS}/teakra/src/btdmp.cpp ${MS}/teakra/src/disassembler.cpp
  ${MS}/teakra/src/dma.cpp ${MS}/teakra/src/timer.cpp ${MS}/teakra/src/memory_interface.cpp ${MS}/teakra/src/mmio.cpp
  ${MS}/teakra/src/parser.cpp ${MS}/teakra/src/processor.cpp ${MS}/teakra/src/teakra.cpp)
set_target_properties(melonds_teakra PROPERTIES CXX_STANDARD 17)
target_include_directories(melonds_teakra PUBLIC ${MS}/teakra/include PRIVATE ${MS}/teakra/src)
target_link_libraries(melonds_core PRIVATE melonds_teakra)

if(MSVC)
  # Third-party code: no warnings, and the GNU semantics melonDS expects (wrapping signed overflow).
  target_compile_options(melonds_core PRIVATE /w /clang:-fwrapv)
  target_compile_options(melonds_teakra PRIVATE /w)
  target_compile_definitions(melonds_core PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX _USE_MATH_DEFINES)
  target_include_directories(melonds_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/compat)
  # sha1.c detects endianness from POSIX headers only.
  set_source_files_properties(${MS}/sha1/sha1.c PROPERTIES COMPILE_DEFINITIONS
    "LITTLE_ENDIAN=1234;BIG_ENDIAN=4321;PDP_ENDIAN=3412;BYTE_ORDER=1234")
else()
  target_compile_options(melonds_core PRIVATE -w -fwrapv)
  target_compile_options(melonds_teakra PRIVATE -w)
  if(SWITCH)
    target_include_directories(melonds_core PRIVATE ${NTR_ENGINE_DIR}/frontend/switch/include)
    set_source_files_properties(${MS}/sha1/sha1.c PROPERTIES COMPILE_DEFINITIONS
      "LITTLE_ENDIAN=1234;BIG_ENDIAN=4321;PDP_ENDIAN=3412;BYTE_ORDER=1234")
  endif()
endif()
if(WIN32)
  target_link_libraries(melonds_core PRIVATE ole32 comctl32 wsock32 ws2_32)
elseif(SWITCH)
  # libnx provides pthreads via -lpthread (no libdl on Switch).
  target_link_libraries(melonds_core PRIVATE pthread)
  target_link_libraries(melonds_teakra PRIVATE pthread)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(melonds_core PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
  target_link_libraries(melonds_teakra PRIVATE Threads::Threads)
endif()

# ---- SDL3 (zlib licence): window, input and audio for the game executable ----
# Downloaded at configure time into the build directory (not vendored). Switch uses frontend/switch/ instead.
if(FFCC_BUILD_GAME AND NOT SWITCH)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG "${NTR_SDL_VERSION}"
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL)
  FetchContent_MakeAvailable(SDL3)

endif()
