/* WP-FIX-28: what capi.sas_hold reads next to the C ABI (test only): the attitude loop of the active vessel, link by link, noted between the modules'
 * FixedUpdate and FlightIntegrator.Integrate (the forces are still on the parts then). All vectors in the axes of the vessel's reference transform
 * (x pitch, y roll, z yaw); torques in kN m about the centre of mass. */
#ifndef SAS_PROBE_H
#define SAS_PROBE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sas_note {
    double ut;
    int packed;
    double error;           /* degrees between the nose and what the SAS holds: its target direction, or (stability assist) where the nose was at sas_arm */
    double rate[3];         /* Vessel.angularVelocity, rad/s */
    double ctrl[3];         /* ctrlState pitch, roll, yaw */
    double gimbal[2];       /* ModuleGimbal.actuationLocal x, y of the pushing part, degrees */
    double thrust;          /* ModuleEngines.finalThrust, kN */
    double force;           /* |sum of the engine part's forces|, kN */
    double force_angle;     /* degrees between that force and the nose */
    double engine_torque[3], wheel_torque[3];
    double potential[3];    /* VesselSAS: max of posTorque, negTorque */
    double moi[3];
    double accel_max[3];    /* VesselSAS.angularAccelerationMax */
    double rotation_length; /* |partTransform.rotation| of the engine part */
    double worst_length;    /* the largest | |partTransform.rotation| - 1 | of all parts */
} sas_note;

/* 1 when the active vessel has its bodies and is not packed; `engine_part` is the part that pushes */
int sas_arm(const char* engine_part);
/* the note of the last tick; 0: none since the last call */
int sas_read(sas_note* out);

#ifdef __cplusplus
}
#endif

#endif
