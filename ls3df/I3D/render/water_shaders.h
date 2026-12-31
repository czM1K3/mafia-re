#pragma once

// The water's shaders (Water.cpp), assembled from Mafia.FusionFix's WaterD3D8.vs and WaterD3D8.ps, whose text is
// here for reading. The vertex shader has no dcl instructions: Direct3D 8 takes the declaration apart from the code.

#if 0
; Reflective water, Direct3D 8 path (vertex part)
; c0-c3   object to clip space (transposed)
; c4-c6   object to world space (transposed rows)
; c7      camera position
; c8-c11  object to reflection texture space: (u*w, v*w, w) scaled down
; c12-c15 two wave layers: u = dot((x, z, 1), c12), v = dot((x, z, 1), c13) ...
; c16     0, 1, 0.01, 2
; c17     fog end, 1 / (fog end - fog start)
; c18     direction to the sun
vs_1_1
dcl_position v0
dcl_color v1
dcl_texcoord v2

m4x4 r7, v0, c0
mov oPos, r7
m4x3 r0.xyz, v0, c4
m4x4 r1, v0, c8
mov oT0.xyz, r1.xyz

mov r2.x, r0.x
mov r2.y, r0.z
mov r2.z, c16.y
dp3 oT1.x, r2, c12
dp3 oT1.y, r2, c13
dp3 oT2.x, r2, c14
dp3 oT2.y, r2, c15

; view vector and sun half vector, stored as (x, z, y) like the wave normals and left unnormalized: the water's
; triangles are large, so they are interpolated as the exact affine vector and normalized per pixel
add r3.xyz, c7, -r0
dp3 r3.w, r3, r3
rsq r4.w, r3.w
mul r4.w, r3.w, r4.w
mul r5.xyz, c18, r4.w
add r5.xyz, r3, r5
mul r3.xyz, r3, c16.z
mul r5.xyz, r5, c16.z
mov oT3.x, r3.x
mov oT3.y, r3.z
mov oT3.z, r3.y
mov oT5.x, r5.x
mov oT5.y, r5.z
mov oT5.z, r5.y

mov oT4.xy, v2
mov oD0, v1

; linear fog from the view depth
add r6.x, c17.x, -r7.w
mul oFog, r6.x, c17.y
#endif
static const DWORD water_vs[] = {
    0xfffe0101, 0x00000014, 0x800f0007, 0x90e40000, 0xa0e40000, 0x00000001, 0xc00f0000, 0x80e40007,
    0x00000015, 0x80070000, 0x90e40000, 0xa0e40004, 0x00000014, 0x800f0001, 0x90e40000, 0xa0e40008,
    0x00000001, 0xe0070000, 0x80a40001, 0x00000001, 0x80010002, 0x80000000, 0x00000001, 0x80020002,
    0x80aa0000, 0x00000001, 0x80040002, 0xa0550010, 0x00000008, 0xe0010001, 0x80e40002, 0xa0e4000c,
    0x00000008, 0xe0020001, 0x80e40002, 0xa0e4000d, 0x00000008, 0xe0010002, 0x80e40002, 0xa0e4000e,
    0x00000008, 0xe0020002, 0x80e40002, 0xa0e4000f, 0x00000002, 0x80070003, 0xa0e40007, 0x81e40000,
    0x00000008, 0x80080003, 0x80e40003, 0x80e40003, 0x00000007, 0x80080004, 0x80ff0003, 0x00000005,
    0x80080004, 0x80ff0003, 0x80ff0004, 0x00000005, 0x80070005, 0xa0e40012, 0x80ff0004, 0x00000002,
    0x80070005, 0x80e40003, 0x80e40005, 0x00000005, 0x80070003, 0x80e40003, 0xa0aa0010, 0x00000005,
    0x80070005, 0x80e40005, 0xa0aa0010, 0x00000001, 0xe0010003, 0x80000003, 0x00000001, 0xe0020003,
    0x80aa0003, 0x00000001, 0xe0040003, 0x80550003, 0x00000001, 0xe0010005, 0x80000005, 0x00000001,
    0xe0020005, 0x80aa0005, 0x00000001, 0xe0040005, 0x80550005, 0x00000001, 0xe0030004, 0x90e40002,
    0x00000001, 0xd00f0000, 0x90e40001, 0x00000002, 0x80010006, 0xa0000011, 0x81ff0007, 0x00000005,
    0xc00f0001, 0x80000006, 0xa0550011, 0x0000ffff,
};

#if 0
; Reflective water, Direct3D 8 path (pixel part)
; stage 0: reflection, stages 1 and 2: wave normals, stage 3: the game's water texture, stages 4 and 5: a cube map
; that normalizes the view and half vectors, which come per vertex from large triangles
; c0 reflection distortion (in screen space: scaled by the depth the lookup divides by), c1 tint of the game's water
; (a quarter, the color is taken four times), c2 fresnel scale, c3 sun highlight, c4 fresnel bias
ps_1_4
texld r1, t1
texld r2, t2
texld r4, t3
texld r5, t5
texcrd r0.xyz, t0
add_d2 r3.xyz, r1_bx2, r2_bx2
mul r1.xy, r3, r0.z
mad r0.xy, r1, c0, r0
dp3_sat r1, r3, r4_bx2
dp3_sat r2, r3, r5_bx2
mul r1, 1-r1, 1-r1
mul r2, r2, r2
mul r2, r2, r2
phase
texld r0, r0_dz
texld r3, t4
mul r2.rgb, r2, r2
mul r2.rgb, r2, r2
mad_sat r1.rgb, r1, c2, c4
mul_x4 r3.rgb, r3, v0
mul r3.rgb, r3, c1
lrp r0.rgb, r1, r0, r3
mad r0.rgb, r2, c3, r0
+mov r0.a, r3.a
#endif
static const DWORD water_ps[] = {
    0xffff0104, 0x00000042, 0x800f0001, 0xb0e40001, 0x00000042, 0x800f0002, 0xb0e40002, 0x00000042,
    0x800f0004, 0xb0e40003, 0x00000042, 0x800f0005, 0xb0e40005, 0x00000040, 0x80070000, 0xb0e40000,
    0x00000002, 0x8f070003, 0x84e40001, 0x84e40002, 0x00000005, 0x80030001, 0x80e40003, 0x80aa0000,
    0x00000004, 0x80030000, 0x80e40001, 0xa0e40000, 0x80e40000, 0x00000008, 0x801f0001, 0x80e40003,
    0x84e40004, 0x00000008, 0x801f0002, 0x80e40003, 0x84e40005, 0x00000005, 0x800f0001, 0x86e40001,
    0x86e40001, 0x00000005, 0x800f0002, 0x80e40002, 0x80e40002, 0x00000005, 0x800f0002, 0x80e40002,
    0x80e40002, 0x0000fffd, 0x00000042, 0x800f0000, 0x89e40000, 0x00000042, 0x800f0003, 0xb0e40004,
    0x00000005, 0x80070002, 0x80e40002, 0x80e40002, 0x00000005, 0x80070002, 0x80e40002, 0x80e40002,
    0x00000004, 0x80170001, 0x80e40001, 0xa0e40002, 0xa0e40004, 0x00000005, 0x82070003, 0x80e40003,
    0x90e40000, 0x00000005, 0x80070003, 0x80e40003, 0xa0e40001, 0x00000012, 0x80070000, 0x80e40001,
    0x80e40000, 0x80e40003, 0x00000004, 0x80070000, 0x80e40002, 0xa0e40003, 0x80e40000, 0x40000001,
    0x80080000, 0x80ff0003, 0x0000ffff,
};
