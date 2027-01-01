// Draws models and creatures with the RSX (ps3_model.c). The engine still decides
// what is drawn, sets the textures and chooses the lights.
#ifndef PS3_MODEL_H
#define PS3_MODEL_H

#include "ps3_mesh.h"

#include <mds.h>
#include <mms.h>

#ifdef __cplusplus
extern "C" {
#endif

// Draw with the engine's current state. "index" is the model's number in
// objmodel.c. False: the engine has to draw it itself.
BOOL Ps3ModelDraw(int index, mds_model *model, const mds_parm *parms, const mxs_vector *scale, BOOL lit);
BOOL Ps3ModelDrawMesh(int index, mms_model *model, mms_custom_data *custom);
// The things in the HUD look the same for a long time. What was worked out to draw one of them can be
// written down and used again. The textures have to be set as for Ps3ModelDraw().
typedef struct
{
   const mds_model *source; // NULL: nothing is written down
   int index, partCount, near;
   sPs3MeshState state;
   sPs3MeshLight light;
   tPs3MeshPart parts[4];
} sPs3ModelRecord;
// The next Ps3ModelDraw() writes here. NULL: no longer.
void Ps3ModelWriteDown(sPs3ModelRecord *record);
// False: there is nothing to repeat.
BOOL Ps3ModelRepeat(const sPs3ModelRecord *record);
// Done by the functions above if need be.
void Ps3ModelPrepare(int index, mds_model *model);
void Ps3ModelPrepareMesh(int index, mms_model *model);
// The engine frees this model.
void Ps3ModelForget(int index);

// For drawing other things: the engine's state now. False: the engine has to draw them itself.
BOOL Ps3ModelGetState(sPs3MeshState *state);
// What r3_set_color() makes of a number.
void Ps3ModelGetColor(int number, float color[3]);
void Ps3ModelSetRows(float rows[3][4], const mxs_trans *trans);

// Command of the remote console ("!name arguments"). False if unknown.
BOOL Ps3ModelCommand(const char *name, const char *arguments);

#ifdef __cplusplus
}
#endif

#endif // PS3_MODEL_H
