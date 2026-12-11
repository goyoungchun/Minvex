// Distances passed to the cloud field are in kilometres. Both the background
// and the ground shadow use the same X/Z wind offset and shape.
float hash31(vec3 p) {
    p = fract(p*vec3(.1031,.1030,.0973));
    p += dot(p, p.yxz+33.33);
    return fract((p.x+p.y)*p.z);
}
float noise3(vec3 p) {
    vec3 cell = floor(p);
    vec3 u = fract(p);
    u = u*u*(3.0-2.0*u);
    vec4 corners = vec4(
        mix(hash31(cell), hash31(cell+vec3(1,0,0)), u.x),
        mix(hash31(cell+vec3(0,1,0)), hash31(cell+vec3(1,1,0)), u.x),
        mix(hash31(cell+vec3(0,0,1)), hash31(cell+vec3(1,0,1)), u.x),
        mix(hash31(cell+vec3(0,1,1)), hash31(cell+vec3(1,1,1)), u.x));
    return mix(mix(corners.x,corners.y,u.y), mix(corners.z,corners.w,u.y), u.z);
}
float cloud_field_density(vec2 field_xz, float h, float coverage, float density, float footprint) {
    if (h <= 0.0 || h >= 1.0) { return 0.0; }
    float profile = smoothstep(0.0,.22,h)*(1.0-smoothstep(.53,1.0,h));
    vec3 q = vec3(field_xz,h*1.2);
    float weather = noise3(vec3(q.xy*.27,16.1));
    float smoothness = smoothstep(.28,1.1,footprint);
    float shape = mix(noise3(q)*.76+weather*.24,.18+weather*.64,smoothness)+profile*.08;
    float threshold = mix(.83,.20,coverage);
    if (footprint < .40 && shape > threshold-.07) {
        shape += (noise3(q*2.9+17.0)-.5)*.30*(1.0-smoothstep(.13,.40,footprint));
        if (footprint < .17) {
            shape += (noise3(q*7.1+29.0)-.5)*.12*(1.0-smoothstep(.05,.17,footprint));
        }
    }
    return smoothstep(threshold,threshold+.19,shape)*profile*density;
}
