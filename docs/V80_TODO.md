# v80 TODO — movement link, smoothing, cursor, reticle, ground guard

1. Movement ↔ camera (found channel):
   - `FUN_142122EA0` (RVA 0x2122EA0) consumes axes float[2] from `FUN_14017C420`.
   - Hook with MinHook; rotate axes by `delta = wrap(g_rig_yaw + 2.35619449F)` before consumer.
   - Gate: third-person + `[rig] move_with_camera=1`; identity in native/F8-off.
   - Preserve magnitude; do not change speed (server-safe input channel).
2. Mouse smoothing/jitter: add `[rig] smooth` displayed-yaw/elev lerp; reduce cursor warp
   feedback; hide OS cursor while orbit capture is active; restore on Alt/panels/F8-off.
3. Reticle: center diamond overlay (click-through, alpha, resize-following), visible only in
   third person; config `[rig] reticle`.
4. Ground cut-off: add `[rig] ground_margin` clamp (camera height above follow floor); document
   that spring-arm wall collision remains open. If a validated level raycast lands, wire it.
5. Production runtime: add MinHook axis hook + smoothing + cursor + overlay + ground clamp;
   update config/example/manifest/supported-builds/docs; build/tests; live verify; package/zip.
6. Do not ship dev keytrace/axishook DLLs; they are test-only.
