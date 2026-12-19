// ray/sphere for impostors: returns false if missed; outputs view-space hit point and normal
bool sphereHit(vec3 centerV, float r, vec3 quadV, out vec3 pV, out vec3 nV) {
    vec3 ro, rd;
    if (camPos.w > 0.5) { ro = vec3(quadV.xy, centerV.z + r * 4.0); rd = vec3(0.0, 0.0, -1.0); }
    else { ro = vec3(0.0); rd = normalize(quadV); }
    vec3 oc = ro - centerV;
    float b = dot(oc, rd);
    float c = dot(oc, oc) - r * r;
    float h = b * b - c;
    if (h < 0.0) return false;
    float t = -b - sqrt(h);
    pV = ro + rd * t;
    nV = normalize(pV - centerV);
    return true;
}
