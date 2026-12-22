#include "graphics/graph3d/mirror.h"
#include "mikupan_renderer_internal.h"
#include "graphics/graph3d/sglib.h"
#include "sce/libvu0.h"
#include "mikupan_pipeline.h"
#include "mikupan_gpu.h"
#include "mikupan_profiler.h"
#include "mikupan_shader.h"
#include "mikupan/mikupan_utils.h"
#include <math.h>
#include <string.h>

mat4 WorldClipView = {0};
mat4 WorldView = {0};
mat4 projection = {0};
mat4 ViewClip = {0};
mat4 WorldClip = {0};
static mat4 g_cached_model_matrix;
static int  g_has_cached_model = 0;

float* MikuPan_GetWorldClipView()
{
    return (float*)&WorldClipView;
}

float* MikuPan_GetWorldClip()
{
    return (float*)&WorldClip;
}

void MikuPan_SetWorldClipView()
{
    MikuPan_SetModelTransformMatrix(WorldClipView);
}

static void MikuPan_RecomputeAndUploadDerived(void)
{
    mat4 mv, mvp, vp;
    mat3 mv3, view3, normalMatrix3, viewNormalMatrix3;

    // mv = view * model
    if (g_has_cached_model)
    {
        glm_mat4_mul(WorldView, g_cached_model_matrix, mv);
    }
    else
    {
        glm_mat4_copy(WorldView, mv);
    }

    // mvp = projection * mv
    glm_mat4_mul(projection, mv, mvp);

    // vp = projection * view (used by shaders that don't apply model — e.g. 0xA)
    glm_mat4_mul(projection, WorldView, vp);

    // normalMatrix3 = transpose(inverse(mv_3x3))
    glm_mat4_pick3(mv, mv3);
    glm_mat3_inv(mv3, normalMatrix3);
    glm_mat3_transpose(normalMatrix3);

    // viewNormalMatrix3 = transpose(inverse(view_3x3))
    glm_mat4_pick3(WorldView, view3);
    glm_mat3_inv(view3, viewNormalMatrix3);
    glm_mat3_transpose(viewNormalMatrix3);

    MikuPan_SetUniformMatrix4fvToAllShaders((float*)mvp,               "mvp");
    MikuPan_SetUniformMatrix4fvToAllShaders((float*)mv,                "modelView");
    MikuPan_SetUniformMatrix4fvToAllShaders((float*)vp,                "viewProj");
    MikuPan_SetUniformMatrix3fvToAllShaders((float*)normalMatrix3,     "normalMatrix");
    MikuPan_SetUniformMatrix3fvToAllShaders((float*)viewNormalMatrix3, "viewNormalMatrix");
}

const float* MikuPan_CurrentModelMatrix()
{
    return g_has_cached_model ? &g_cached_model_matrix[0][0] : nullptr;
}

void MikuPan_SetModelTransformMatrix(sceVu0FVECTOR *m)
{
    if (g_has_cached_model && memcmp(g_cached_model_matrix, m, sizeof(g_cached_model_matrix)) == 0)
    {
        return;
    }

    memcpy(g_cached_model_matrix, m, sizeof(g_cached_model_matrix));
    g_has_cached_model = 1;

    MikuPan_PerfStateChange();

    MikuPan_SetUniformMatrix4fvToAllShaders((float*)m, "model");
    MikuPan_RecomputeAndUploadDerived();
}

void MikuPan_SetViewProjectionMatrices(float *view_matrix,
                                       float *projection_matrix)
{
    memcpy(WorldView, view_matrix, sizeof(WorldView));
    memcpy(projection, projection_matrix, sizeof(projection));
    glm_mat4_mul(projection, WorldView, WorldClipView);
    memcpy(WorldClip, WorldClipView, sizeof(WorldClip));

    MikuPan_SetUniformMatrix4fvToAllShaders((float*)WorldView, "view");
    MikuPan_SetUniformMatrix4fvToAllShaders((float*)projection, "projection");
    MikuPan_RecomputeAndUploadDerived();
}

void MikuPan_SetWorldSpaceModelTransform(void)
{
    sceVu0FMATRIX identity;
    sceVu0UnitMatrix(identity);
    MikuPan_SetModelTransformMatrix(identity);
}

void MikuPan_InvalidateModelTransformCache(void)
{
    g_has_cached_model = 0;
}

void MikuPan_SetupCamera(MikuPan_Camera *mikupan_camera)
{
    // View -> camera->wv
    vec3 center = {0};
    glm_vec3_add(mikupan_camera->p, mikupan_camera->zd, center);
    vec3 up = {0};
    mat4 roll = {0};
    vec3 axis = {0.0f, 0.0f, 1.0f};
    glm_mat4_identity(roll);
    glm_rotate(roll, -mikupan_camera->roll, axis);
    glm_mat4_mulv3(roll, mikupan_camera->yd, 1.0f, up);
    glm_lookat(mikupan_camera->p, center, up, WorldView);

    // Projection -> camera->vcv
    glm_mat4_zero(projection);
    //glm_perspective(mikupan_camera->fov, (float)MikuPan_GetWindowWidth() / (float)MikuPan_GetWindowHeight(), 10.0f, mikupan_camera->farz, projection);
    float nearz = 10.0f;
    float farz  = mikupan_camera->farz;
    /* Preserve the original PS2 visible projection at a 4:3 output aspect.
     * The original horizontal and vertical terms are independent. Keep the
     * vertical term fixed and add only horizontal view for wider targets. */
    const float base_aspect = 4.0f / 3.0f;
    const int render_width = MikuPan_GetWindowWidth();
    const int render_height = MikuPan_GetWindowHeight();
    const float safe_aspect =
        (render_width > 0 && render_height > 0)
            ? (float)render_width / (float)render_height
            : base_aspect;
    float focalHalfH = PS2_CENTER_Y * 0.5f;
    float scrz = focalHalfH / tanf(mikupan_camera->fov * 0.5f) * 2.0f;
    float rscrz = nearz / scrz;
    const float original_half_width = 320.0f;
    const float original_half_height = 112.0f;
    const float half_h = original_half_height * rscrz;
    const float half_w = original_half_width * rscrz * safe_aspect / base_aspect;
    float gsxv = half_w;
    float gsyv = half_h;
    float l = -gsxv;
    float r =  gsxv;
    float b = -gsyv;
    float t =  gsyv;

    projection[0][0] = (2.0f * nearz) / (r - l);
    projection[1][1] = (2.0f * nearz) / (t - b);
    projection[0][2] = (r + l) / (r - l);
    projection[1][2] = (t + b) / (t - b);
    projection[2][2] = -(farz + nearz) / (farz - nearz);
    projection[2][3] = -1.0f;
    projection[3][2] = -(2.0f * farz * nearz) / (farz - nearz);
    projection[3][3] = 0.0f;
    projection[0][0] *= mikupan_camera->ax;
    projection[1][1] *= mikupan_camera->ay;
    glm_mat4_mul(projection, WorldView, WorldClipView);
    MikuPan_SetUniformMatrix4fvToAllShaders((float*)WorldView, "view");
    MikuPan_SetUniformMatrix4fvToAllShaders((float*)projection, "projection");

    // View / projection just changed — refresh the precomputed mvp/modelView/etc.
    MikuPan_RecomputeAndUploadDerived();

    /* CPU-side clipping and the GL path must use the same view-projection
     * basis. Keep the camera's legacy GS screen matrix separate for effects
     * that still consume GS field coordinates. */
    memcpy(WorldClip, WorldClipView, sizeof(WorldClip));
    memcpy(mikupan_camera->wc, WorldClip, sizeof(mikupan_camera->wc));
    memcpy(mikupan_camera->wcv, WorldClipView, sizeof(mikupan_camera->wcv));

    SgSetClipMtx(WorldClip);
    SgSetClipVMtx(WorldClipView);
}

void MikuPan_Setup3D()
{
    MikuPan_SetRenderState3D();
    MikuPan_GPUSetCullBack();
}

void MikuPan_SetupMirrorMtx(float* mtx)
{
    MikuPan_SetRenderState3DMirror();

    mat4 out = {0};
    mat4 m = {0};

    mat4 original_inverse;
    glm_mat4_inv(WorldView, original_inverse);
    glm_mat4_make(mtx, m);
    glm_mat4_mul(WorldView, m, out);
    memcpy(WorldView, out, sizeof(WorldView));

    // Clip the reflected view at the mirror, excluding geometry behind its surface.
    vec4 plane = {mir_norm[0], mir_norm[1], mir_norm[2],
        -(mir_norm[0] * mir_center[0] + mir_norm[1] * mir_center[1] +
          mir_norm[2] * mir_center[2])};
    float side = plane[0] * original_inverse[3][0] +
                 plane[1] * original_inverse[3][1] +
                 plane[2] * original_inverse[3][2] + plane[3];
    if (side < 0.0f)
    {
        for (int i = 0; i < 4; ++i)
            plane[i] = -plane[i];
    }

    mat4 inverse_view, inverse_projection;
    glm_mat4_inv(WorldView, inverse_view);
    glm_mat4_transpose(inverse_view);
    vec4 eye_plane;
    glm_mat4_mulv(inverse_view, plane, eye_plane);
    glm_mat4_inv(projection, inverse_projection);
    vec4 corner = {eye_plane[0] >= 0.0f ? 1.0f : -1.0f,
                   eye_plane[1] >= 0.0f ? 1.0f : -1.0f, 1.0f, 1.0f};
    vec4 q;
    glm_mat4_mulv(inverse_projection, corner, q);
    float dot = glm_vec4_dot(eye_plane, q);
    if (fabsf(dot) > 0.00001f)
    {
        for (int i = 0; i < 4; ++i)
            projection[i][2] = eye_plane[i] * (2.0f / dot) - projection[i][3];
        MikuPan_SetUniformMatrix4fvToAllShaders((float*)projection, "projection");
    }
    glm_mat4_mul(projection, WorldView, WorldClipView);
    memcpy(WorldClip, WorldClipView, sizeof(WorldClip));

    MikuPan_SetUniformMatrix4fvToAllShaders((float*)WorldView, "view");
    MikuPan_RecomputeAndUploadDerived();
}
