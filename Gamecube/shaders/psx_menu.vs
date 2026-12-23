/*
 * PolyLatte - PlayStation emulator for the Wii U
 * Copyright (C) 2026 Etsitpab
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#version 450
#extension GL_ARB_separate_shader_objects : require

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_vcoord;

layout(location = 0) out vec2 v_coord;

void main() {
    gl_Position = vec4(a_pos, 0.0, 1.0);
    v_coord = a_vcoord;
}
