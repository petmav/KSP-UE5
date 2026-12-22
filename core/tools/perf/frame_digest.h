/*
 * WP-PERF-1: a hash of everything the C ABI publishes after a frame (snapshot, node details, terrain meshes, effects, every view), so
 * that two builds can be compared bit for bit: `frame_bench ... digest` prints one hash per domain over all frames of the run.
 *
 * Values are hashed as bytes, strings by content, pointers never. Spans include the structs' padding: garbage there could only make two
 * equal builds look different.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "kspcore/kspcore_frame.h"
#include "kspcore/kspcore_fx.h"
#include "kspcore/kspcore_view.h"

enum { DIGEST_SNAPSHOT, DIGEST_TERRAIN, DIGEST_FX, DIGEST_HUD, DIGEST_ORBITS, DIGEST_STAGING, DIGEST_CONICS, DIGEST_RESOURCES, DIGEST_TARGET, DIGEST_COUNT };
static const char* const digest_names[DIGEST_COUNT] = {"snapshot", "terrain", "fx", "hud", "orbits", "staging", "conics", "resources", "target"};
static uint64_t digests[DIGEST_COUNT], digest_bytes[DIGEST_COUNT];

static void dg_bytes(int d, const void* data, size_t n) {
    const unsigned char* p = (const unsigned char*)data;
    uint64_t h = digests[d], w;
    digest_bytes[d] += n;
    h = (h ^ n) * 1099511628211ull;
    for (; n >= 8; n -= 8, p += 8) {
        memcpy(&w, p, 8);
        h = (h ^ w) * 1099511628211ull;
        h ^= h >> 32;
    }
    for (; n > 0; --n, ++p) h = (h ^ *p) * 1099511628211ull;
    digests[d] = h;
}
static void dg_text(int d, const char* s) { dg_bytes(d, s != NULL ? s : "<null>", s != NULL ? strlen(s) : 6); }
/* the bytes from field `first` to the end of field `last` */
#define DG_SPAN(d, p, first, last) dg_bytes(d, &(p)->first, (size_t)((const char*)&(p)->last - (const char*)&(p)->first) + sizeof((p)->last))

static void digest_frame(kspcore_sim* sim) {
    const kspcore_snapshot_view* s = kspcore_snapshot(sim);
    const kspcore_node_detail* detail = NULL;
    const kspcore_fx_view* fx = kspcore_fx(sim);
    const kspcore_navball_view* nav = kspcore_view_navball(sim);
    const kspcore_readouts_view* read = kspcore_view_readouts(sim);
    const kspcore_staging_view* stack = kspcore_view_staging(sim);
    const kspcore_flight_view* flight = kspcore_view_flight(sim);
    const kspcore_screen_message* message = NULL;
    const kspcore_orbit_view* orbit = NULL;
    const kspcore_patch_view* patch = NULL;
    const kspcore_maneuver_view* node = NULL;
    const kspcore_resource_row* row = NULL;
    uint32_t i, n;
    size_t k, count;

    DG_SPAN(DIGEST_SNAPSHOT, s, frame, camera);
    for (i = 0; i < s->body_count; ++i) {
        DG_SPAN(DIGEST_SNAPSHOT, &s->bodies[i], id, id);
        dg_text(DIGEST_SNAPSHOT, s->bodies[i].name);
        DG_SPAN(DIGEST_SNAPSHOT, &s->bodies[i], flags, radius);
    }
    for (i = 0; i < s->vessel_count; ++i) {
        DG_SPAN(DIGEST_SNAPSHOT, &s->vessels[i], id, id);
        dg_text(DIGEST_SNAPSHOT, s->vessels[i].name);
        DG_SPAN(DIGEST_SNAPSHOT, &s->vessels[i], flags, reserved1);
    }
    dg_bytes(DIGEST_SNAPSHOT, s->parts, s->part_count * sizeof *s->parts);
    for (i = 0; i < s->node_count; ++i) {
        DG_SPAN(DIGEST_SNAPSHOT, &s->nodes[i], part_id, part_id);
        dg_text(DIGEST_SNAPSHOT, s->nodes[i].node_name);
        DG_SPAN(DIGEST_SNAPSHOT, &s->nodes[i], local_position, node);
    }
    count = kspcore_node_details(sim, &detail);
    for (k = 0; k < count; ++k) dg_bytes(DIGEST_SNAPSHOT, &detail[k], sizeof *detail);
    for (i = 0; i < s->event_count; ++i) {
        DG_SPAN(DIGEST_SNAPSHOT, &s->events[i], kind, d);
        dg_text(DIGEST_SNAPSHOT, s->events[i].text);
    }

    for (i = 0; i < s->quads_added_count; ++i) {
        const kspcore_terrain_quad* q = &s->quads_added[i];
        const float* const arrays[] = {q->quad.positions, q->quad.normals, q->quad.tangents, q->quad.uv, q->quad.uv2, q->quad.uv3, q->quad.uv4, q->quad.colors};
        const size_t width[] = {3, 3, 4, 2, 2, 2, 2, 4};
        DG_SPAN(DIGEST_TERRAIN, q, build_serial, body_id);
        DG_SPAN(DIGEST_TERRAIN, &q->quad, id, origin);
        for (k = 0; k < sizeof arrays / sizeof arrays[0]; ++k)
            if (arrays[k] != NULL) dg_bytes(DIGEST_TERRAIN, arrays[k], width[k] * sizeof(float) * (size_t)q->quad.vertex_count);
        dg_bytes(DIGEST_TERRAIN, q->quad.indices, sizeof(int) * (size_t)q->quad.index_count);
        dg_bytes(DIGEST_TERRAIN, &q->quad.collider, sizeof q->quad.collider);
    }
    for (i = 0; i < s->quads_removed_count; ++i) dg_bytes(DIGEST_TERRAIN, &s->quads_removed[i], sizeof s->quads_removed[i]);

    for (i = 0; fx != NULL && i < fx->emitter_count; ++i) {
        const kspcore_fx_emitter* e = &fx->emitters[i];
        DG_SPAN(DIGEST_FX, e, part_id, flags);
        dg_text(DIGEST_FX, e->effect_name), dg_text(DIGEST_FX, e->class_name), dg_text(DIGEST_FX, e->model);
        dg_text(DIGEST_FX, e->model_file), dg_text(DIGEST_FX, e->transform_name);
        DG_SPAN(DIGEST_FX, e, min_emission, local_scale);
    }
    for (i = 0; fx != NULL && i < fx->audio_count; ++i) {
        const kspcore_fx_audio* a = &fx->audio[i];
        DG_SPAN(DIGEST_FX, a, part_id, flags);
        dg_text(DIGEST_FX, a->clip), dg_text(DIGEST_FX, a->clip_file), dg_text(DIGEST_FX, a->effect_name);
        DG_SPAN(DIGEST_FX, a, volume, plays);
    }
    for (i = 0; fx != NULL && i < fx->event_count; ++i) {
        const kspcore_fx_event* e = &fx->events[i];
        DG_SPAN(DIGEST_FX, e, part_id, source_id);
        dg_text(DIGEST_FX, e->effect_name), dg_text(DIGEST_FX, e->clip), dg_text(DIGEST_FX, e->clip_file);
        DG_SPAN(DIGEST_FX, e, volume, power);
    }

#ifdef KSPCORE_FX_LEGACY_PARTICLE
    for (i = 0; fx != NULL && i < fx->legacy_count; ++i) {
        const kspcore_fx_legacy* l = &fx->legacy[i];
        DG_SPAN(DIGEST_FX, l, part_id, transform_index);
        dg_text(DIGEST_FX, l->prefab), dg_text(DIGEST_FX, l->object_path), dg_text(DIGEST_FX, l->groups), dg_text(DIGEST_FX, l->transform_name);
        DG_SPAN(DIGEST_FX, l, local_position, plays);
    }
#endif

    if (nav != NULL) dg_bytes(DIGEST_HUD, nav, sizeof *nav);
    if (read != NULL) dg_bytes(DIGEST_HUD, read, sizeof *read);
    if (flight != NULL) dg_bytes(DIGEST_HUD, flight, sizeof *flight);
    n = kspcore_view_screen_messages(sim, &message);
    for (i = 0; i < n; ++i) {
        DG_SPAN(DIGEST_HUD, &message[i], style, start_time);
        dg_text(DIGEST_HUD, message[i].text);
    }

    n = kspcore_view_orbits(sim, &orbit);
    for (i = 0; i < n; ++i) {
        DG_SPAN(DIGEST_ORBITS, &orbit[i], vessel_id, point_count);
        dg_bytes(DIGEST_ORBITS, orbit[i].points, 3u * sizeof(double) * orbit[i].point_count);
        dg_bytes(DIGEST_ORBITS, orbit[i].sample_e, sizeof(double) * orbit[i].point_count);
        DG_SPAN(DIGEST_ORBITS, &orbit[i], draw_end, caption_line2);
#ifdef KSPCORE_TARGET_ASCENDING_NODE
        DG_SPAN(DIGEST_ORBITS, &orbit[i], line_opacity, icon_visible);
#endif
    }

#ifdef KSPCORE_TARGET_ASCENDING_NODE /* WP-UE-04c */
    {
        const kspcore_burn_view* burn = kspcore_view_burn(sim);
        const kspcore_target_view* target = kspcore_view_target(sim);
        if (burn != NULL) DG_SPAN(DIGEST_TARGET, burn, valid, marker_count);
        for (i = 0; burn != NULL && i < burn->marker_count; ++i) {
            DG_SPAN(DIGEST_TARGET, &burn->markers[i], stage, offset_marker);
            dg_text(DIGEST_TARGET, burn->markers[i].label);
        }
        if (target != NULL) DG_SPAN(DIGEST_TARGET, target, valid, marker_count);
        for (i = 0; target != NULL && i < target->marker_count; ++i) dg_bytes(DIGEST_TARGET, &target->markers[i], sizeof target->markers[i]);
    }
#endif

    if (stack != NULL) {
        DG_SPAN(DIGEST_STAGING, stack, valid, stage_count);
        DG_SPAN(DIGEST_STAGING, stack, delta_v_ready, total_burn_time);
        for (i = 0; i < stack->stage_count; ++i) dg_bytes(DIGEST_STAGING, &stack->stages[i], sizeof stack->stages[i]);
        for (i = 0; i < stack->icon_count; ++i) {
            DG_SPAN(DIGEST_STAGING, &stack->icons[i], part_id, part_id);
            dg_text(DIGEST_STAGING, stack->icons[i].icon);
            DG_SPAN(DIGEST_STAGING, &stack->icons[i], inverse_stage, active);
        }
    }

    n = kspcore_view_patches(sim, &patch);
    for (i = 0; i < n; ++i) {
        DG_SPAN(DIGEST_CONICS, &patch[i], index, point_count);
        dg_bytes(DIGEST_CONICS, patch[i].points, 3u * sizeof(double) * patch[i].point_count);
        DG_SPAN(DIGEST_CONICS, &patch[i], ap, ref_body_caption);
    }
    n = kspcore_view_maneuvers(sim, &node);
    for (i = 0; i < n; ++i) dg_bytes(DIGEST_CONICS, &node[i], sizeof node[i]);

    n = kspcore_view_resources(sim, &row);
    for (i = 0; i < n; ++i) {
        DG_SPAN(DIGEST_RESOURCES, &row[i], resource_id, rate);
        dg_text(DIGEST_RESOURCES, row[i].name), dg_text(DIGEST_RESOURCES, row[i].amount_text);
        dg_text(DIGEST_RESOURCES, row[i].max_text), dg_text(DIGEST_RESOURCES, row[i].rate_text);
    }
}
