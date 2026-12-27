# Articulated mob deaths

This client experiment uses the active resource pack's model, texture and death pose. Set `ragdolls` to `true` in `config/mobs.json` and restart to try it. Leave it off to retain Bedrock's original rendering. It does not replace the server's death, XP or loot logic.

The client samples the visible model once, binds [known body layouts](RagdollRoles.md) and uses [the initial velocity and lifetime rules](RagdollPolicy.md) to launch the parts. Unknown models retain their original death animation. World changes clear the captured geometry and texture handles. The [contact solver](RagdollDynamics.md) takes two 25 ms steps per game tick. The client interpolates between tick endpoints.

## What has been checked

- dev.69 captured the husk, cold pig, creeper, cold cow and spider on their first death tick.
- dev.70 submitted geometry without a visible replacement on the tested shader. dev.71 displayed textured bodies through the native particle renderer but also rendered a second dying mob. A chicken used the fallback.
- dev.72 tested a nearby player on snow and on a two-level stone platform. Six supported deaths ran through 1,140 physics steps and 7,002 contacts. A side view showed a tumbling husk and cow reaching the lower level. Body visibility was intermittent.

- dev.73 moved the draw to the world pass. dev.74 corrected inward-facing panels by reversing the geometry and the texture direction together. A cold cow and husk landed on the lower stone platform with visible top and bottom faces. Their two captures produced 314 draws, 380 substeps, 2,696 contacts, no discarded rigs and no broken joints. Inclined plane contact was checked in the standalone solver only.

## Breakable joints

With `ragdolls` enabled in `config/mobs.json`, set `breakable` to `true` and restart. The default `jointBreakForce` is 1. The same threshold applies to force and torque. Nonpositive values leave the joints intact.

On dev.74 the cold cow and husk staircase check recorded 9 broken links out of 10 with breaking enabled and 0 with breaking disabled. Both runs completed 380 substeps with zero discarded rigs. The standalone threshold test applies a known force of 2, checks a break at 1, no break at 2 or 3, and separate torque overload. See [solver details](RagdollDynamics.md).

## Limits

This path uses oriented boxes derived from the posed mesh bounds and a local joint solver. It does not reproduce PhysX exactly. The underlying blocks determine contact on snow. Custom visual snow heights, equipment, inter-body contact and all model variants remain unverified. The death puff is still visible. Player models are excluded.
