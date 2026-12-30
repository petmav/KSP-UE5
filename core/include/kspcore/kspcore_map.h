/*
 * kspcore C ABI v2, domain header "map" (WP-UE-71): the map view's extras in flight. Launch site and KSC nodes (MapView.cs:470-505,
 * SiteNode.cs), waypoints (FinePrint/Waypoint.cs, WaypointManager.cs) with NavWaypoint's marker on the navball, the contracts' target
 * orbits (ContractOrbitRenderer.cs), the click menus (MapContextMenuOptions, OrbitTargeter.cs:537-575, Waypoint.cs:436) and the
 * planetary resource overlay (OverlayGenerator.cs, KbApp_PlanetResources.cs).
 *
 * Positions are metres relative to the snapshot's dominant body, as kspcore_view.h's orbit lines. Pointers are core-owned and valid until
 * the next call of the same function. Without a flight scene every query returns 0.
 */
#ifndef KSPCORE_MAP_H
#define KSPCORE_MAP_H

#include <stddef.h>
#include <stdint.h>

#include "kspcore_c.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KSPCORE_MAP_SITE_KSC 0
#define KSPCORE_MAP_SITE_LAUNCH 1
#define KSPCORE_MAP_SITE_WAYPOINT 2

typedef struct kspcore_map_node {
    uint32_t struct_size;
    int32_t kind;             /* KSPCORE_MAP_SITE_* */
    int32_t id;               /* handle for kspcore_map_menu and the waypoint commands */
    int32_t body_id;
    double position[3];
    float color[4];           /* a waypoint's icon colour (its alpha is the node's) */
    uint8_t navigatable, custom, navigating, occluded;
    const char* icon;         /* "ksc", "launchsite", "runway" or the waypoint's contract icon id */
    const char* caption;      /* lines separated by '\n' */
    float text_color[4];      /* the caption's colour */
} kspcore_map_node;

typedef struct kspcore_map_orbit {
    uint32_t struct_size;
    int32_t reference_body_id;
    int32_t active;           /* the contract is accepted */
    float color[3];
    uint32_t point_count;
    const double* points;     /* 3 per point */
    double ap[3], pe[3], an[3], dn[3];
    uint8_t an_visible;       /* there is an active vessel orbit about the same body */
    const char* ap_caption;   /* lines separated by '\n' */
    const char* pe_caption;
    const char* an_caption;
    const char* dn_caption;
} kspcore_map_orbit;

typedef struct kspcore_map_view {
    uint32_t struct_size;
    uint32_t node_count;
    const kspcore_map_node* nodes;   /* sites first, then waypoints; only what the map shows of the focused body */
    uint32_t orbit_count;
    const kspcore_map_orbit* orbits;
    int32_t site_count;              /* MapViewFiltering's launch site button */
} kspcore_map_view;

int kspcore_map_get_view(kspcore_sim* sim, kspcore_map_view* out);

/* NavWaypoint.cs: the marker on the navball, in NavBall units as kspcore_navball_view's markers */
typedef struct kspcore_nav_waypoint {
    uint32_t struct_size;
    int32_t active;           /* a waypoint is navigated to */
    int32_t visible;          /* draw the marker now */
    float position[3];
    float opacity;
    float color[4];
    const char* icon;         /* the waypoint's icon id */
    const char* name;
    double distance;          /* metres from the active vessel (not shown by KSP's navball) */
} kspcore_nav_waypoint;

int kspcore_map_nav_waypoint(kspcore_sim* sim, kspcore_nav_waypoint* out);

/* What a click offers. kind: */
#define KSPCORE_MAP_MENU_PATCH 0      /* ut: a point of the active vessel's conics */
#define KSPCORE_MAP_MENU_VESSEL 1     /* id: snapshot vessel id */
#define KSPCORE_MAP_MENU_BODY 2       /* id: snapshot body id */
#define KSPCORE_MAP_MENU_NODE 3       /* id: a kspcore_map_node's */

typedef struct kspcore_map_menu_entry {
    uint32_t struct_size;
    const char* label;
    int32_t command;          /* KSPCORE_CMD_*; KSPCORE_CMD_MAP_SET_TARGET comes with i0 = -1: the shell knows its target index */
    int32_t i0;
    double d0;
    int32_t enabled;
} kspcore_map_menu_entry;

typedef struct kspcore_map_menu {
    uint32_t struct_size;
    const char* header;
    uint32_t entry_count;
    const kspcore_map_menu_entry* entries;
} kspcore_map_menu;

int kspcore_map_get_menu(kspcore_sim* sim, int32_t kind, int32_t id, double ut, kspcore_map_menu* out);

#define KSPCORE_CMD_MAP_WARP_TO 460          /* d0: universal time (AutoWarpToUT.OnSelect: TimeWarp.WarpTo) */
#define KSPCORE_CMD_WAYPOINT_NAVIGATE 461    /* i0: node id; on the navigated waypoint it stops the navigation (WaypointNavigation) */
#define KSPCORE_CMD_WAYPOINT_DELETE 462      /* i0: node id of a custom waypoint (DeleteCustomWaypoint) */
#define KSPCORE_CMD_MAP_TRACKING_STATION 463 /* i0: vessel id; "View in Tracking Station": the shell changes the scene, core ignores it */

/* The planetary resource overlay (KbApp_PlanetResources): */
#define KSPCORE_CMD_OVERLAY_SELECT 465       /* text: the resource (name or display name); the shown one again switches the overlay off */
#define KSPCORE_CMD_OVERLAY_STYLE 466        /* i0: 1 lines, 2 dots, 3 solid */
#define KSPCORE_CMD_OVERLAY_COLOR 467        /* i0: MapDisplayTypes: 0 monochrome, 1 inverse, 2 green heat map, 3 blue heat map */
#define KSPCORE_CMD_OVERLAY_CUTOFF 468       /* i0: per cent, clamped to 0..100 */

typedef struct kspcore_overlay_view {
    uint32_t struct_size;
    int32_t active;           /* a texture is on a body */
    int32_t body_id;          /* the body the overlay is for */
    int32_t scanned;          /* that body has been surveyed */
    const char* resource;     /* the resource shown or last chosen, "" before the first choice */
    int32_t style, color_mode, cutoff;
    int32_t width, height;    /* of rgba; row 0 is Unity's bottom row */
    const uint8_t* rgba;
    uint32_t revision;        /* changes when rgba or active do */
} kspcore_overlay_view;

int kspcore_map_get_overlay(kspcore_sim* sim, kspcore_overlay_view* out);

#ifdef __cplusplus
}
#endif
#endif
