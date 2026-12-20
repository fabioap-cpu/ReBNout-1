// Compile a caster for every mesh layout. Reusing the exact position
// function includes body morphs and the game's own transforms.
#undef main
cbuffer SunProjection : register(b2) {
    float4 shadowX, shadowY, shadowZ, screenToView;
};

struct ProjectionVertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

ProjectionVertex main(VertexInput input) {
    VOut mesh = SceneTransform(input);
    float2 localClip = mesh.pos.xy + mesh.pos.w * screenToView.zw;
    float4 view = float4(localClip * screenToView.xy, mesh.pos.w, 1);
    ProjectionVertex o;
    o.position = float4(dot(shadowX, view), dot(shadowY, view), dot(shadowZ, view), 1);
    o.uv = mesh.tc0.xy;
    return o;
}
