#include "gfx/post.h"

#include <math.h>
#include <stddef.h>

#include "raylib.h"
#include "rlgl.h"

#define LEVELS   8.0f   /* steps per color channel */
#define STRENGTH 0.8f   /* how much of the filter shows: 0 off, 1 full */

static RenderTexture2D frame;
static Shader shader;
static int    ok, enabled = 1;
static int    loc_strength, loc_levels, loc_cell, loc_gray;
static float  gray;

void post_init(void)
{
    shader = LoadShader(NULL, "assets/shaders/post.fs");
    ok = IsShaderValid(shader) && shader.id != rlGetShaderIdDefault();
    if (!ok)
        TraceLog(LOG_WARNING, "post: filter shader didn't load, drawing unfiltered");
    loc_strength = GetShaderLocation(shader, "strength");
    loc_levels = GetShaderLocation(shader, "levels");
    loc_cell = GetShaderLocation(shader, "cell");
    loc_gray = GetShaderLocation(shader, "gray");
}

void post_set_gray(float amount) { gray = amount < 0.0f ? 0.0f : (amount > 1.0f ? 1.0f : amount); }

void post_unload(void)
{
    if (frame.id != 0)
        UnloadRenderTexture(frame);
    if (ok)
        UnloadShader(shader);
}

void post_toggle(void) { enabled = !enabled; }
int  post_enabled(void) { return ok && enabled; }

void post_begin(void)
{
    int w = GetRenderWidth(), h = GetRenderHeight();

    if (!post_enabled())
        return;
    /* Match the window; remade when it's resized. */
    if (frame.id == 0 || frame.texture.width != w || frame.texture.height != h) {
        if (frame.id != 0)
            UnloadRenderTexture(frame);
        frame = LoadRenderTexture(w, h);
    }
    BeginTextureMode(frame);
}

void post_end(float pixel)
{
    float strength = STRENGTH, levels = LEVELS, cell = fmaxf(1.0f, floorf(pixel + 0.5f));
    Rectangle src;

    if (!post_enabled())
        return;
    EndTextureMode();

    SetShaderValue(shader, loc_strength, &strength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, loc_levels, &levels, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, loc_cell, &cell, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, loc_gray, &gray, SHADER_UNIFORM_FLOAT);

    /* Render textures are stored upside down: flip while drawing. */
    src = (Rectangle){ 0, 0, (float)frame.texture.width, -(float)frame.texture.height };
    BeginShaderMode(shader);
    DrawTextureRec(frame.texture, src, (Vector2){ 0, 0 }, WHITE);
    EndShaderMode();
}
