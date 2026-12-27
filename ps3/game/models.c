// Shows people and Pokemon on the field with their battle models, and Rui's outfit. A battle model has no field
// animations: it goes into the joint tree of its field model, which the game moves as before, and its joints follow.
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dolphin/dvd.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>

#include "../os/mem.h"
#include "../os/options.h"
#include "twins.h"

#define RUI_FIELD 0x00F30400  // hizuki_b1 in field_common.fsys
#define RUI_DETAIL 0x08110400 // hizuki_a1, only in the town where she joins
#define RUI_SACK 0x0D4E0400   // hizuki_b2, in the same place
#define RUI_BATTLE 0x05861E00 // hizuki_a1 behind a header
#define RUI_BIKE 0x0C6B1000   // the model in bike_hizuki, on the world map: Wes, Rui and the bike in one
#define BATTLE_HEADER 0x40
#define PACKED_AT 0xE0 // the one file of a pkx_*.fsys
#define DETAIL_SIZE 205167
#define SACK_SIZE 169419
#define BIKE_SIZE 346359
// The game reads no model from this file, but it still has Rui's Japanese ones, not compressed, at these byte offsets.
#define JAPANESE_FILE "people_archive.fsys"
#define JAPANESE_DETAIL 1200032
#define JAPANESE_SACK 16514816
#define JAPANESE_BIKE 14278144

// As in include/hsd. Joint: a joint in a model's file. JObj: a joint of a model that the game made from it.
typedef struct Joint {
    char* class_name;
    u32 flags;
    struct Joint* child;
    struct Joint* next;
    void* dobj;
    Vec rotation, scale, position;
    MtxPtr inverse_bind;
    void* robj;
} Joint;

typedef struct AnimJoint {
    struct AnimJoint* child;
    struct AnimJoint* next;
    void* aobj;
    void* robj;
    u32 flags;
} AnimJoint;

// A model in a scene. The game reads the animations from it for as long as the model is open.
typedef struct SceneModel {
    Joint* joint;
    AnimJoint** anims;
    void* material_anims;
    void* shape_anims;
} SceneModel;

typedef struct JObj {
    void* object[2];
    struct JObj* next;
    struct JObj* parent;
    struct JObj* child;
    u32 flags;
    void* dobj;
    f32 srt[10];
    Mtx mtx;
    Vec* scl;
    MtxPtr envelopemtx;
    void* aobj;
    void* robj;
    u32 id; // the address of its Joint
} JObj;

_Static_assert(sizeof(Joint) == 0x40 && sizeof(JObj) == 0x88 && sizeof(SceneModel) == 0x10, "the game's structs");

enum {
    JOBJ_SKELETON_ROOT = 1 << 1,
    JOBJ_HIDDEN = 1 << 4,
    JOBJ_MTX_DIRTY = 1 << 6,
    JOBJ_IK = 3 << 21,
    JOBJ_USER_DEF_MTX = 1 << 23
};

// The SDK's DVDReadPrio, by its name in the symbol map.
extern s32 DVDRead(DVDFileInfo* info, void* addr, s32 length, s32 offset, s32 prio);
extern s32 HSD_ArchiveParse(void* archive, u8* src, u32 size);
extern void* HSD_ArchiveGetPublicAddress(void* archive, const char* symbol);
extern void HSD_JObjSetupMatrixSub(JObj* jobj);
extern void HSD_MtxSRT(Mtx m, Vec* scale, Vec* rotation, Vec* position, Vec* parent_scale);
extern void* GSresFindById(u32 id);
extern JObj* modelGetRenderJObj(void* model);

typedef struct Model {
    enum { UNREAD, READY, FAILED } state;
    u8* file;
    Joint* field[TWIN_FIELD_JOINTS];
    Mtx field_inverse[TWIN_FIELD_JOINTS]; // of the pose the mesh was made in
    Joint* joint[TWIN_JOINTS];
    s8 parent[TWIN_JOINTS];
    Mtx bind[TWIN_JOINTS];
    Vec offset[TWIN_JOINTS]; // from the parent's place to this joint's, in the same pose
    Joint end;
} Model;

typedef struct Skeleton {
    Joint** joint;
    s8* parent;
    Mtx* bind;
    int count, most;
    MtxPtr root; // the matrix of the joint that the inverses are relative to, or NULL
} Skeleton;

#define ROUND32(n) (((n) + 31) & ~31)
static u8 sack_file[ROUND32(SACK_SIZE)] __attribute__((aligned(32)));
static u8 bike_file[ROUND32(BIKE_SIZE)] __attribute__((aligned(32)));
// Models stay once read. The GP reads them, so they cannot come from malloc.
static u8 files[TWIN_BYTES + BATTLE_HEADER] __attribute__((aligned(32)));
static u32 files_used;
static Model models[TWINS];
static Model* rui;
static int sack_state;

// The outfits differ in 2750 words of the detailed model: its texture and some vertex positions.
#define MAX_CHANGES 3000
static struct {
    u32 at, word[2]; // the byte offset in the model, and its word in each outfit (OPT_OUTFIT)
} change[MAX_CHANGES];
static int changes;
static int worn; // the outfit (OPT_OUTFIT) that her detailed model has now

static void add_joints(Skeleton* s, Joint* joint, int parent)
{
    for (; joint != NULL; joint = joint->next) {
        const int i = s->count++;

        if (i >= s->most) {
            return;
        }
        s->joint[i] = joint;
        s->parent[i] = (s8) parent;
        // The inverse comes first: the place of a knee's end is only there, not in position.
        if (joint->inverse_bind == NULL || !PSMTXInverse(joint->inverse_bind, s->bind[i])) {
            HSD_MtxSRT(s->bind[i], &joint->scale, &joint->rotation, &joint->position, NULL);
            if (parent >= 0) {
                PSMTXConcat(s->bind[parent], s->bind[i], s->bind[i]);
            }
        } else if (s->root != NULL) {
            PSMTXConcat(s->root, s->bind[i], s->bind[i]);
        }
        // A Pokemon's mesh is not at this root, which can have a scale, so its inverses need the root's matrix.
        if ((joint->flags & JOBJ_SKELETON_ROOT) && joint->dobj == NULL) {
            s->root = s->bind[i];
        }
        add_joints(s, joint->child, i);
    }
}

// The scene's models, or NULL when there are none. The first word of a model points to its first joint.
static Joint*** scene_models(void* archive)
{
    Joint**** scene = archive != NULL ? HSD_ArchiveGetPublicAddress(archive, "scene_data") : NULL;

    return scene != NULL && *scene != NULL && **scene != NULL ? *scene : NULL;
}

static bool read_part(char* name, void* to, s32 size, s32 offset)
{
    DVDFileInfo info;

    return DVDOpen(name, &info) && DVDRead(&info, to, size, offset, 2) >= 0;
}

// Unpacks the first size bytes of the disc's LZSS: a 16-byte header, then a flag bit for each byte (1) or copy from the
// last 4096 bytes (0). False when the data is wrong or too short.
static bool unpack(const u8* in, u32 in_size, u8* out, u32 size)
{
    const u8* const end = in + in_size;
    u32 n = 0, flags = 0;

    if (memcmp(in, "LZSS", 4) != 0) {
        return false;
    }
    in += 16;
    while (n < size) {
        flags >>= 1;
        if (!(flags & 0x100)) {
            if (end - in < 1) {
                return false;
            }
            flags = *in++ | 0xFF00;
        }
        if (flags & 1) {
            if (end - in < 1) {
                return false;
            }
            out[n++] = *in++;
        } else {
            u32 back, length;

            if (end - in < 2) {
                return false;
            }
            // The first byte of the output is at 0xFEE of the 4096-byte window.
            back = (n + 0xFEE - (in[0] | (in[1] & 0xF0) << 4)) & 0xFFF;
            back = back == 0 ? 0x1000 : back;
            length = (in[1] & 0xF) + 3;
            in += 2;
            for (; length != 0 && n < size; length--, n++) {
                out[n] = n >= back ? out[n - back] : 0;
            }
        }
    }
    return true;
}

// Finds the words of Rui's Japanese model that differ from the worldwide one in file, which must not be parsed yet.
static bool read_changes(const u8* file)
{
    u8* japanese = malloc(ROUND32(DETAIL_SIZE));
    bool ok = japanese != NULL && read_part(JAPANESE_FILE, japanese, ROUND32(DETAIL_SIZE), JAPANESE_DETAIL);
    u32 at;

    changes = 0;
    for (at = 0; ok && at < DETAIL_SIZE / 4 * 4; at += 4) {
        const u32 a = *(u32*) (file + at), b = *(u32*) (japanese + at);

        if (a != b) {
            ok = changes < MAX_CHANGES;
            if (ok) {
                change[changes].at = at;
                change[changes].word[OUTFIT_WORLDWIDE] = a;
                change[changes++].word[OUTFIT_JAPANESE] = b;
            }
        }
    }
    free(japanese);
    return ok;
}

// Puts the chosen outfit on a detailed model in memory.
static void wear(u8* base)
{
    const int outfit = ps3_option(OPT_OUTFIT);
    int i;

    for (i = 0; i < changes; i++) {
        *(u32*) (base + change[i].at) = change[i].word[outfit];
    }
    ps3_mem_written(base, DETAIL_SIZE);
}

static Vec place(Mtx m)
{
    return (Vec) { m[0][3], m[1][3], m[2][3] };
}

// Unpacks the model of pkx_NAME.fsys, without its battle header, to a place in files.
static bool read_file(const char* name, u8* to, u32* size)
{
    char path[40];
    DVDFileInfo info;
    u8* packed;
    bool ok = false;

    snprintf(path, sizeof(path), "pkx_%s.fsys", name);
    if (!DVDOpen(path, &info) || info.length <= PACKED_AT + 16) {
        return false;
    }
    packed = malloc(ROUND32(info.length));
    if (packed != NULL && DVDRead(&info, packed, ROUND32(info.length), 0, 2) >= 0) {
        const u8* in = packed + PACKED_AT;
        const u32 length = info.length - PACKED_AT;

        // The header starts with the model's size. The battle's own data after the model stays out.
        if (unpack(in, length, to, BATTLE_HEADER)) {
            *size = *(u32*) to;
            ok = *size <= (u32) (files + sizeof(files) - to) - BATTLE_HEADER &&
                 unpack(in, length, to, BATTLE_HEADER + *size);
        }
    }
    free(packed);
    if (ok) {
        memmove(to, to + BATTLE_HEADER, *size);
    }
    return ok;
}

// The eyes and mouths of a Pokemon are rows in a texture, and only the battle's animations choose one. This chooses as
// the field model has them: open eyes (row 0) for the dobj at part, a smile (row 1) for the next one.
static void open_eyes(const Joint* joint, int part)
{
    void** dobj = joint->dobj;
    int i;

    for (i = 0; dobj != NULL && i <= part + 1; i++, dobj = dobj[1]) {
        void** mobj = dobj[2];
        f32* tobj = mobj != NULL ? mobj[2] : NULL;

        if (i >= part && tobj != NULL) {
            tobj[11] = (f32) (part - i); // translate.y
        }
    }
}

static bool read_model(Model* m, const Twin* twin)
{
    u32 archive[32];
    Skeleton s = { m->joint, m->parent, m->bind, 0, twin->joints };
    Joint*** scene;
    u32 size;
    int i;

    m->file = files + files_used;
    if (!read_file(twin->name, m->file, &size)) {
        return false;
    }
    if (twin->id == RUI_FIELD && (size != DETAIL_SIZE || !read_changes(m->file))) {
        return false;
    }
    if (HSD_ArchiveParse(archive, m->file, size) != 0) {
        return false;
    }
    // The parse turned offsets into addresses: an outfit must not write over one.
    for (i = 0; twin->id == RUI_FIELD && i < changes; i++) {
        if (*(u32*) (m->file + change[i].at) != change[i].word[OUTFIT_WORLDWIDE]) {
            return false;
        }
    }
    ps3_mem_written(m->file, size);
    scene = scene_models(archive);
    if (scene == NULL) {
        return false;
    }
    add_joints(&s, **scene, -1);
    if (s.count != twin->joints) {
        return false;
    }
    for (i = 0; twin->eyes != 0 && i < twin->joints; i++) {
        if (!(m->joint[i]->flags & JOBJ_HIDDEN)) {
            open_eyes(m->joint[i], twin->eyes);
        }
    }
    for (i = 0; i < twin->joints; i++) {
        Vec at = place(m->bind[i]);

        if (i != 0) {
            Vec from = place(m->bind[m->parent[i]]);

            PSVECSubtract(&at, &from, &m->offset[i]);
        }
        // Hidden in the file: the ball, which only the battle's animations show.
        if (m->joint[i]->flags & JOBJ_HIDDEN) {
            m->joint[i]->dobj = NULL;
        }
        // place_joints sets the matrices.
        m->joint[i]->flags = (m->joint[i]->flags & ~(u32) JOBJ_IK) | JOBJ_USER_DEF_MTX;
        m->joint[i]->robj = NULL;
    }
    files_used += ROUND32(size);
    return true;
}

// Adds the detailed model to the joint tree of the field model's file in memory. The game loads that file again for each
// place, so this has to run again, and it leaves a tree that has the model already.
static void graft(Model* m, const Twin* twin, Joint* root)
{
    s8 parent[TWIN_FIELD_JOINTS];
    Mtx bind[TWIN_FIELD_JOINTS];
    Skeleton s = { m->field, parent, bind, 0, twin->field_joints };
    Joint** last;
    const Joint* end = root;
    int i;

    for (last = &root->child; *last != NULL; last = &(*last)->next) {
        if (*last == m->joint[0]) {
            return;
        }
        end = *last;
    }
    add_joints(&s, root, -1);
    if (s.count != twin->field_joints) {
        OSReport("models: the field model of %s has %d joints\n", twin->name, s.count);
        m->field[0] = NULL;
        return;
    }
    for (i = 0; i < twin->field_joints; i++) {
        PSMTXInverse(bind[i], m->field_inverse[i]);
        if (i == 0 || i != twin->keep) {
            m->field[i]->dobj = NULL;
        }
    }
    // Behind the field's joints, because the game counts joints in tree order. It gives the flags of the last child to a
    // joint of its own (GSmodelCenterNull), so an empty joint with the old last child's flags ends the list.
    m->end = (Joint) { .flags = end->flags, .scale = { 1.0f, 1.0f, 1.0f } };
    m->joint[0]->next = &m->end;
    *last = m->joint[0];
    OSReport("models: %s is on the field\n", twin->name);
}

static Model* detailed(u32 id)
{
    int i;

    for (i = 0; i < TWINS && twins[i].id != id; i++) {
    }
    if (i == TWINS) {
        return NULL;
    }
    if (models[i].state == UNREAD) {
        models[i].state = read_model(&models[i], &twins[i]) ? READY : FAILED;
        if (models[i].state == FAILED) {
            OSReport("models: %s cannot be read\n", twins[i].name);
        } else if (id == RUI_FIELD) {
            rui = &models[i];
            OSReport("models: Rui's outfits read, %d words differ\n", changes);
        }
    }
    return models[i].state == READY ? &models[i] : NULL;
}

// The model with the sack has another layout in each outfit, so the scene switches between its own and the whole
// Japanese one.
static void choose_sack(Joint*** scene)
{
    static u32 archive[32];
    static Joint** japanese;
    static Joint** own;

    if (sack_state == UNREAD && ps3_option(OPT_OUTFIT) == OUTFIT_JAPANESE) {
        sack_state = FAILED;
        if (read_part(JAPANESE_FILE, sack_file, sizeof(sack_file), JAPANESE_SACK) &&
            HSD_ArchiveParse(archive, sack_file, SACK_SIZE) == 0 && scene_models(archive) != NULL)
        {
            ps3_mem_written(sack_file, sizeof(sack_file));
            japanese = *scene_models(archive);
            sack_state = READY;
        }
        OSReport("models: Rui with the sack %s\n", sack_state == READY ? "read" : "cannot be read");
    }
    if (sack_state != READY) {
        return;
    }
    if (*scene != japanese) {
        own = *scene;
    }
    *scene = ps3_option(OPT_OUTFIT) == OUTFIT_JAPANESE ? japanese : own;
}

// The Japanese bike has 9 more joints at 27, and 8 of them make particles that the worldwide one does not have.
// This takes their animation away, so only the outfit differs.
#define EXTRA_FIRST 27
#define EXTRA_COUNT 9
static void still_extra(AnimJoint* anim, int* n)
{
    for (; anim != NULL; anim = anim->next) {
        const int i = (*n)++;

        if (i >= EXTRA_FIRST && i < EXTRA_FIRST + EXTRA_COUNT) {
            anim->aobj = NULL;
        }
        still_extra(anim->child, n);
    }
}

// The bike has another layout in each outfit too. Its id is the model itself, not the file, so its content changes.
static void choose_bike(SceneModel* model)
{
    static SceneModel japanese, own;
    static int state;

    if (state == UNREAD && ps3_option(OPT_OUTFIT) == OUTFIT_JAPANESE) {
        u32 archive[32];
        Joint*** scene = NULL;

        state = FAILED;
        if (read_part(JAPANESE_FILE, bike_file, sizeof(bike_file), JAPANESE_BIKE) && *(u32*) bike_file == BIKE_SIZE &&
            HSD_ArchiveParse(archive, bike_file, BIKE_SIZE) == 0)
        {
            scene = scene_models(archive);
        }
        if (scene != NULL) {
            int n = 0;

            japanese = *(SceneModel*) *scene;
            still_extra(japanese.anims[0], &n);
            ps3_mem_written(bike_file, sizeof(bike_file));
            state = READY;
        }
        OSReport("models: Rui on the bike %s\n", state == READY ? "read" : "cannot be read");
    }
    if (state != READY || model == NULL) {
        return;
    }
    if (model->joint != japanese.joint) {
        own = *model;
    }
    *model = ps3_option(OPT_OUTFIT) == OUTFIT_JAPANESE ? japanese : own;
}

// Does a model of Rui need wear? From the disc it has the worldwide outfit, so not before the Japanese one is chosen.
static bool outfit_needed(void)
{
    return rui != NULL || (ps3_option(OPT_OUTFIT) == OUTFIT_JAPANESE && detailed(RUI_FIELD) != NULL);
}

static bool known(u32 id)
{
    int i;

    for (i = 0; i < TWINS && twins[i].id != id; i++) {
    }
    return i < TWINS || id == RUI_DETAIL || id == RUI_SACK;
}

void* __real_floorOpenObject(u32 id);
void* __wrap_floorOpenObject(u32 id)
{
    u8* archive = known(id) ? GSresFindById(id) : NULL;
    Joint*** scene = scene_models(archive);

    if (id == RUI_BIKE) {
        choose_bike(GSresFindById(id));
    } else if (scene == NULL) {
        // A model that nothing here changes, or one that was not found, which the game reports.
    } else if (id == RUI_SACK) {
        choose_sack(scene);
    } else if (id == RUI_DETAIL) {
        if (*(u32*) archive == DETAIL_SIZE && outfit_needed()) {
            wear(*(u8**) (archive + 0x40)); // the file, in HSD_Archive
        }
    } else {
        Model* m = ps3_option(OPT_MODELS) != 0 ? detailed(id) : NULL;

        if (m != NULL) {
            graft(m, &twins[m - models], **scene);
        }
    }
    return __real_floorOpenObject(id);
}

void* __real_GSresGetResource(u32 group, u32 id);
void* __wrap_GSresGetResource(u32 group, u32 id)
{
    u8* resource = __real_GSresGetResource(group, id);

    if (id == RUI_BATTLE && resource != NULL && *(u32*) (resource + BATTLE_HEADER) == DETAIL_SIZE && outfit_needed()) {
        wear(resource + BATTLE_HEADER);
    }
    return resource;
}

typedef struct Found {
    JObj* field[TWIN_FIELD_JOINTS];
    JObj* detail[TWIN_JOINTS];
    int fields, details;
} Found;

// The game can add joints of its own, so a joint counts only if its id is the next in the list.
static void find_joints(Found* f, const Model* m, const Twin* twin, JObj* jobj)
{
    for (; jobj != NULL; jobj = jobj->next) {
        if (f->fields < twin->field_joints && jobj->id == (u32) m->field[f->fields]) {
            f->field[f->fields++] = jobj;
        } else if (f->details < twin->joints && jobj->id == (u32) m->joint[f->details]) {
            f->detail[f->details++] = jobj;
        }
        find_joints(f, m, twin, jobj->child);
    }
}

static void place_joints(JObj* root)
{
    Mtx moved[TWIN_FIELD_JOINTS]; // from the pose the mesh was made in to now
    Mtx own[TWIN_JOINTS];
    const Twin* twin;
    Model* m;
    Found f;
    u32 child;
    int i, r, c;

    if (root == NULL) {
        return;
    }
    child = root->child != NULL ? root->child->id : 0;
    for (i = 0; i < TWINS; i++) {
        if (models[i].field[0] != NULL && (root->id == (u32) models[i].field[0] || child == (u32) models[i].field[0])) {
            break;
        }
    }
    if (i == TWINS) {
        return;
    }
    m = &models[i];
    twin = &twins[i];
    f.fields = f.details = 0;
    find_joints(&f, m, twin, root);
    if (f.fields != twin->field_joints || f.details != twin->joints) {
        return;
    }
    if (m == rui && worn != ps3_option(OPT_OUTFIT)) {
        wear(m->file);
        worn = ps3_option(OPT_OUTFIT);
    }
    if (twin->hides != 0) {
        f.detail[twin->hidden]->flags = (f.detail[twin->hidden]->flags & ~(u32) JOBJ_HIDDEN) |
                                        (f.field[twin->hides]->flags & JOBJ_HIDDEN);
    }
    for (i = 0; i < twin->field_joints; i++) {
        if ((f.field[i]->flags & (JOBJ_USER_DEF_MTX | JOBJ_MTX_DIRTY)) == JOBJ_MTX_DIRTY) {
            HSD_JObjSetupMatrixSub(f.field[i]);
        }
        PSMTXConcat(f.field[i]->mtx, m->field_inverse[i], moved[i]);
    }
    for (i = 0; i < twin->joints; i++) {
        const Follow* follow = &twin->follow[i];
        const f32 mix = follow->mix * 0.25f;
        MtxPtr out = f.detail[i]->mtx;

        for (r = 0; r < 3; r++) {
            for (c = 0; c < 4; c++) {
                const f32 a = moved[follow->a][r][c];

                own[i][r][c] = a + (moved[follow->b][r][c] - a) * mix;
            }
        }
        PSMTXConcat(own[i], m->bind[i], out);
        if (!follow->anchored) {
            const int parent = m->parent[i];
            Vec from = place(f.detail[parent]->mtx), step;

            PSMTXMultVecSR(own[parent], &m->offset[i], &step);
            out[0][3] = from.x + step.x;
            out[1][3] = from.y + step.y;
            out[2][3] = from.z + step.z;
        }
    }
}

void __real_HSD_JObjDispAll(JObj* jobj, MtxPtr vmtx, u32 flags, u32 rendermode);
void __wrap_HSD_JObjDispAll(JObj* jobj, MtxPtr vmtx, u32 flags, u32 rendermode)
{
    place_joints(jobj);
    __real_HSD_JObjDispAll(jobj, vmtx, flags, rendermode);
}

// The game measures a model with this before the first picture of it.
void __real_GSmodelParse(void* model, u8 visible, void* disp, void* arg);
void __wrap_GSmodelParse(void* model, u8 visible, void* disp, void* arg)
{
    place_joints(modelGetRenderJObj(model));
    __real_GSmodelParse(model, visible, disp, arg);
}
