/* written by core/tools/wp32b/reference.py: the expected values of capi.eva, from the part configs and the C# formulas (cited there) */
#ifndef WP32B_EVA_REFERENCE_H
#define WP32B_EVA_REFERENCE_H

#define EVA_REF_KERBAL_MASS 0.094 /* t: kerbalCrewMass + evaChute + evaJetpack + 5 units of EVA Propellant */
#define EVA_REF_PROPELLANT 5.0 /* units: evaJetpack */
#define EVA_REF_PROPELLANT_DENSITY 0.005 /* t / unit */
#define EVA_REF_GRAVITY_PAD 9.756618786246921 /* m/s^2 in the rotating frame */
#define EVA_REF_LADDER_UP_COMMAND 0.6 /* m/s: what KerbalEVA commands */
#define EVA_REF_LADDER_UP 0.4048676242750615 /* m/s */
#define EVA_REF_LADDER_DOWN 0.7951323757249384 /* m/s */
#define EVA_REF_WALK_SPEED 0.8 /* m/s: what KerbalEVA commands */
#define EVA_REF_WALK_AFTER_FRICTION 0.5853543867025677 /* m/s: what a fixed step leaves of it */
#define EVA_REF_RUN_SPEED 2.2 /* m/s */
#define EVA_REF_RUN_AFTER_FRICTION 1.9853543867025678 /* m/s */
#define EVA_REF_TURN_RATE 4.0 /* rad/s (KerbalEVA.cs:4824) */
#define EVA_REF_JUMP_SPEED 3.1914893617021276 /* m/s at take-off */
#define EVA_REF_JUMP_HEIGHT 0.49051653377284854 /* m, in fixed steps */
#define EVA_REF_PUSHOFF_SPEED 0.9574468085106382 /* m/s */
#define EVA_REF_PACK_ACCELERATION 2.7542553191489363 /* m/s^2 with full tanks */
#define EVA_REF_PACK_THRUST 0.2589 /* kN */
#define EVA_REF_PACK_RATE 0.025 /* units/s */
#define EVA_REF_SWIM_SPEED 0.8 /* m/s */
#define EVA_REF_SWIM_AFTER_DRAG 0.768 /* m/s: rb.drag = buoyancyWaterDragSlow (PartBuoyancy.cs:589) */
#define EVA_REF_CRASH_TOLERANCE 50.0 /* m/s: Part.HandleCollision (Part.cs:3615) */
#define EVA_REF_STUMBLE_SPEED 3.5 /* m/s */

#endif
