#pragma once

#include "ofMain.h"
#include <string>
#include <vector>
#include <map>

// some codes are adapted from mpv's user_shaders.c which is released under LGPL-2.1-or-later
// https://github.com/mpv-player/mpv/blob/master/video/out/gpu/user_shaders.h

// bstr replacement for mpv compatibility
struct bstr {
    const char* start;
    size_t len;
};

bstr make_bstr(const char* s, size_t l) {
    bstr b;
    b.start = s;
    b.len = l;
    return b;
}

// Shader expression evaluation (from mpv)
#define MAX_SZEXP_SIZE 32
#define SHADER_MAX_HOOKS 16
#define SHADER_MAX_BINDS 16

enum szexp_op {
    SZEXP_OP_ADD,
    SZEXP_OP_SUB,
    SZEXP_OP_MUL,
    SZEXP_OP_DIV,
    SZEXP_OP_MOD,
    SZEXP_OP_NOT,
    SZEXP_OP_GT,
    SZEXP_OP_LT,
    SZEXP_OP_EQ,
};

enum szexp_tag {
    SZEXP_END = 0,
    SZEXP_CONST,
    SZEXP_VAR_W,
    SZEXP_VAR_H,
    SZEXP_OP2,
    SZEXP_OP1,
};

struct szexp {
    szexp_tag tag;
    union {
        float cval;
        //bstr varname;
        szexp_op op;
    } val;
	char varname_buf[32];

    szexp() {}
};

struct gl_transform {
    float m[2][2];
    float t[2];
};

const gl_transform identity_trans = {
    {{1.0f, 0.0f}, {0.0f, 1.0f}},
    {0.0f, 0.0f}
};

struct compute_info {
    bool active;
    int block_w, block_h;
    int threads_w, threads_h;
    bool directly_writes;

    compute_info() : active(false), block_w(0), block_h(0),
        threads_w(0), threads_h(0), directly_writes(false) {}
};

struct gl_user_shader_hook {
    std::string pass_desc;
    std::vector<std::string> hook_tex;
    std::vector<std::string> bind_tex;
    std::string save_tex;
    std::string pass_body;
    gl_transform offset;
    bool align_offset;
    szexp width[MAX_SZEXP_SIZE];
    szexp height[MAX_SZEXP_SIZE];
    szexp cond[MAX_SZEXP_SIZE];
    int components;
    compute_info compute;

    gl_user_shader_hook() : pass_desc("(unknown)"), offset(identity_trans),
        align_offset(false), components(0) {
        // Default width/height to HOOKED
        width[0].tag = SZEXP_VAR_W;
		std::string hooked_str = "HOOKED";
		std::snprintf(width[0].varname_buf, sizeof(width[0].varname_buf), "%s", hooked_str.c_str());
        height[0].tag = SZEXP_VAR_H;
		std::snprintf(height[0].varname_buf, sizeof(height[0].varname_buf), "%s", hooked_str.c_str());
		// Default condition to true
        cond[0].tag = SZEXP_CONST;
        cond[0].val.cval = 1.0f;
    }
};

// Shader pass compiled for OpenGL
struct ShaderPass {
    ofShader shader;
    ofFbo fbo;
    std::string save_name;
    std::vector<std::string> bind_textures;
    szexp width_expr[MAX_SZEXP_SIZE];
    szexp height_expr[MAX_SZEXP_SIZE];
    int width_result;
    int height_result;
    bool is_final_pass;
    std::string pass_desc;

    ShaderPass() : width_result(0), height_result(0), is_final_pass(false) {
        // Initialize expressions to default
        width_expr[0].tag = SZEXP_CONST;
        width_expr[0].val.cval = 0;
        height_expr[0].tag = SZEXP_CONST;
        height_expr[0].val.cval = 0;
    }
};

class ofxAnime4K {
public:
    ofxAnime4K();
    ~ofxAnime4K();

    // Load and parse shader file
    bool setupShader(const std::string& shaderPath);

    // Draw upscaled texture
    void drawUpscale(const ofTexture& inputTex, float x, float y, float w, float h);

    // Get upscale factor
    int getUpscaleFactor() const { return upscaleFactor; }

    // Debug info
    std::string getDebugInfo() const;

    void debugDraw();

protected:
    // mpv parser functions (adapted)
    bool parseShaderFile(const std::string& content);
    bool parseHook(bstr& body, gl_user_shader_hook& hook);
    bool parseRPNSizeExpr(const std::string& line, szexp out[MAX_SZEXP_SIZE]);
    bool evalSizeExpr(const szexp expr[MAX_SZEXP_SIZE], float& result,
        const std::map<std::string, ofVec2f>& textureSizes);

    // String utilities (bstr compatible)
    bstr bstrStrip(bstr str);
    bstr bstrSplitChar(bstr& str, char delim);
    bool bstrEatStart(bstr& str, const char* prefix);
    bool bstrEatEnd(bstr& str, const char* suffix);
    bool bstrEquals(bstr str, const char* cmp);
    bstr bstrGetLine(bstr& str);
    std::string bstrToString(bstr str);

    // Shader compilation
    bool compilePass(const gl_user_shader_hook& hook, ShaderPass& pass);
    std::string generateVertexShader();
    std::string generateFragmentShader(const gl_user_shader_hook& hook);
    std::string preprocessShaderBody(const std::string& body,
        const std::vector<std::string>& bindTextures);

    // Execution
    void executePipeline(const ofTexture& inputTex, ofFbo& outputFbo);
    void setupFBOs(int inputWidth, int inputHeight);

    std::vector<ShaderPass> passes;
    std::map<std::string, ofFbo*> savedTextures;
    int upscaleFactor;
    bool isSetup;
    ofFbo outputFbo;
};
