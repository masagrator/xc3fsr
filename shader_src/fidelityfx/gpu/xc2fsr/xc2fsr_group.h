// xc2fsr (XC2FSR_GROUP_STRIPS = 1): the module may dispatch a pass as (N, groups down, strips) instead of (groups across,
// groups down, 1): the GPU starts groups in x, y, z order, so it then walks the frame in N-group-wide vertical strips
// (top to bottom) instead of full rows: neighbouring groups run close in time, for the texture cache. A group's pixels and
// work are the same as in the row order (same results); groups past the right edge (last strip) return at once.
// With the normal dispatch (z = 1) the ids are the usual ones.
FfxUInt32x2 XC2FSR_GroupId()
{
#if XC2FSR_GROUP_STRIPS > 1
    return FfxUInt32x2(gl_WorkGroupID.z * FfxUInt32(XC2FSR_GROUP_STRIPS) + gl_WorkGroupID.x, gl_WorkGroupID.y);   // fixed strip width
#elif XC2FSR_GROUP_STRIPS
    return FfxUInt32x2(gl_WorkGroupID.z * gl_NumWorkGroups.x + gl_WorkGroupID.x, gl_WorkGroupID.y);
#else
    return gl_WorkGroupID.xy;
#endif
}
FfxUInt32x2 XC2FSR_GlobalId(FfxUInt32x2 uGroupSize)   // the pass's local size (gl_WorkGroupSize isn't set yet where this is included)
{
#if XC2FSR_GROUP_STRIPS > 1
    return gl_GlobalInvocationID.xy + FfxUInt32x2(gl_WorkGroupID.z * FfxUInt32(XC2FSR_GROUP_STRIPS) * uGroupSize.x, 0u);
#elif XC2FSR_GROUP_STRIPS
    return XC2FSR_GroupId() * uGroupSize + gl_LocalInvocationID.xy;
#else
    return gl_GlobalInvocationID.xy;
#endif
}
