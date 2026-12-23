/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#version 450
#extension GL_ARB_separate_shader_objects : require

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_col;
layout(location = 3) in vec4 a_xf;
layout(location = 4) in vec4 a_pm;
layout(location = 5) in vec2 a_md;
layout(location = 6)  in vec4 a_qe0a;
layout(location = 7)  in vec4 a_qe0b;
layout(location = 8)  in vec4 a_qe1a;
layout(location = 9)  in vec4 a_qe1b;
layout(location = 10) in vec4 a_qe2a;
layout(location = 11) in vec4 a_qe2b;
layout(location = 12) in vec4 a_qe3a;
layout(location = 13) in vec4 a_qe3b;
layout(location = 14) in vec4 a_qs0;
layout(location = 15) in vec4 a_qs1;

layout(location = 0) out vec4 v_col;
layout(location = 1) out vec2 v_uv;
layout(location = 2) flat out vec4 v_pm;
layout(location = 3) out vec2 v_md;
layout(location = 4) out vec2 v_pos;
layout(location = 5)  out vec4 v_qe0a;
layout(location = 6)  out vec4 v_qe0b;
layout(location = 7)  out vec4 v_qe1a;
layout(location = 8)  out vec4 v_qe1b;
layout(location = 9)  out vec4 v_qe2a;
layout(location = 10) out vec4 v_qe2b;
layout(location = 11) out vec4 v_qe3a;
layout(location = 12) out vec4 v_qe3b;
layout(location = 13) out vec4 v_xf;
layout(location = 14) out vec4 v_qs0;
layout(location = 15) out vec4 v_qs1;

void main() {
    gl_Position = vec4(a_pos.x * a_xf.x + a_xf.z,
                       a_pos.y * a_xf.y + a_xf.w, 0.0, 1.0);
    v_col = a_col;
    v_uv  = a_uv;
    v_pm  = a_pm;
    v_md  = a_md;
    v_pos = a_pos;
    v_qe0a = a_qe0a; v_qe0b = a_qe0b;
    v_qe1a = a_qe1a; v_qe1b = a_qe1b;
    v_qe2a = a_qe2a; v_qe2b = a_qe2b;
    v_qe3a = a_qe3a; v_qe3b = a_qe3b;
    v_qs0 = a_qs0;   v_qs1 = a_qs1;
    v_xf  = a_xf;
}
