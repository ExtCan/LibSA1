/*
 * sa1_pose_edit.h - the pose edit layer (SA1_API_POSE_EDIT, 1.0.0-beta2 lane b2-pose; sadc docs/research/gsa1_100_photo.md 4.14, 6.9,
 * 8.1, 10 PE1-PE7 with the review's RY.8). Internal: not part of the public API (that is libsa1.h's section "pose edits").
 *
 * HOST DEVIATION D-P1, RENDER ONLY. A held character's joints turned by the host: the layer copies what the character last drew (the
 * last pair's draws at alpha 1, or the CPU pose of a puppet / a hidden pair), finds the node of the body's tree each drawn model
 * belongs to, gives every node a frame (drawn, or the CPU pose's local transform from the nearest framed parent), keeps a turn per
 * node, and makes the render output, the mesh and the indexed geometry from the copy with every point of a turned node and of its
 * descendants moved rigidly (then the body's own weld list again, types 1-3, so the skin between two parts follows both). Nothing
 * of it is ever written into a world or a game structure: no strict trace can move (PE2). The layer is dropped by the character's
 * next tick, a pose of a puppet, its world's destruction and its destruction (sa1_character.c).
 */
#ifndef SA1_POSE_EDIT_H
#define SA1_POSE_EDIT_H

#include "sa1_internal.h"
#include "sa1_capture.h"

struct sa1k_char;
typedef struct sa1pe_layer sa1pe_layer;

/* What sa1_character.c shows the layer of one character at sa1_character_pose_begin (sa1pe_view_of). */
typedef struct sa1pe_view {
    const sa1_charset *cs;
    int32_t kind;
    uint32_t create_flags;              /* SA1_CREATE_* */
    int32_t has_world;
    const sa1_meshbuf *cur;             /* the last pair's draws; NULL: the CPU pose is the output (a puppet, a hidden pair) */
    const sa1_render *base;             /* the render output now at alpha 1 (render_build: the last pair as drawn, the cutscene lift
                                           in it; or the CPU pose with the hidden pair's blob shadow appended) */
    uint32_t base_src_tris;             /* the first base_src_tris triangles of base are the source's (cur's idx, or the CPU
                                           geometry's indices), corner for corner; the rest (a hidden pair's shadow) is not */
    const sa1_geometry *geom;           /* the indexed geometry now (sa1_character_geometry) */
    int32_t object;                     /* the object the CPU pose draws (the action's, with the General form's substitution) */
    int32_t motion;                     /* its motion, -1: none (the bind pose) */
    float frame;                        /* the motion's frame */
    float root_pos[3];                  /* the drawn root (host): the drawn step's for a pair, the instance's for the CPU pose */
    float root_yaw;
    float cpu_pos[3];                   /* the CPU pose's root (host; sa1_instance.position) */
    float cpu_yaw;
    struct sa1k_char *skin;             /* a worn skin (NULL: none) */
    int32_t skin_file;                  /* 1: the skin is a custom skin from files (refused in beta 2; set by sa1_pose_edit.c) */
    int32_t skin_flying;                /* 1: the skin draws a flown row (sa1k_flying) */
    sa1pe_layer **slot;                 /* the character's layer */
    uint32_t *rgen;                     /* sa1_render.generation of the character: bumped by every change of the layer */
    sa1_capture *cap;                   /* the world's capture: its guest reader shows the body's tree as the world holds it (the
                                           models the game swapped in, the objects it linked in); NULL without a world */
} sa1pe_view;

/* sa1_character.c: the view of character `id` (SA1_ERR_NOT_FOUND: no such character). Builds the render output at alpha 1 first */
sa1_status sa1pe_view_of(sa1_context *ctx, sa1_character_id id, sa1pe_view *v);
/* sa1_character.c: where character `id` keeps its layer (*slot: NULL without one), and its generation counter; NULL: no such
   character */
sa1pe_layer **sa1pe_slot_of(const sa1_context *ctx, sa1_character_id id, uint32_t **rgen);
/* sa1_character.c: the CPU pose of the view's object / motion / frame at the CPU root into `inst` (allocated by the caller for
   the kind's charset): SA1 world node matrices in inst->node_mtx, host ones in inst->geom.node_matrices; the look task's head
   and eyes as the world turned them (render only). While the world's emote draws a MOTION step on the view's object, that
   motion at its frame instead (as pose_eval_current shows a hidden pair) */
sa1_status sa1pe_cpu_pose(sa1_context *ctx, sa1_character_id id, const sa1pe_view *v, sa1_instance *inst);

/* sa1_pose_edit.c, for sa1_character.c's render step while a layer is on: the layer's output (never NULL for a layer) */
const sa1_render *sa1pe_layer_render(const sa1pe_layer *L);
const sa1_geometry *sa1pe_layer_geometry(const sa1pe_layer *L);
void sa1pe_layer_free(const sa1_context *ctx, sa1pe_layer *L);

/* sa1_pose.c: the weld pass of object `object` (types 1-3, in table order, as the CPU evaluator's) on a caller's points: node i's
   point k is pos[3 * (vbase[i] + k)] (vbase[i] == UINT32_MAX: the node has no points here; npts[i]: how many it has, a pair
   beyond is skipped). Only welds between two nodes with want[i] set run (want NULL: all). changed (may be NULL): set to 1 for
   every point it wrote. Returns the number of pairs applied */
uint32_t sa1_pose_welds_apply(const sa1_charset *cs, int32_t object, const uint32_t *vbase, const uint32_t *npts,
                              const uint8_t *want, float *pos, float *nrm, uint8_t *changed);
/* sa1_pose.c: node `node`'s local transform of object `object` at rest (its pos, ang, scl and flags: 3x4, column vectors) */
void sa1_pose_rest_local(const sa1_charset *cs, int32_t object, uint32_t node, double m[12]);

#endif /* SA1_POSE_EDIT_H */