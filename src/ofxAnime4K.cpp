#include "ofxAnime4K.h"
#include <cmath>
#include <sstream>
#include <algorithm>
#include <string>

// some codes are adapted from mpv's user_shaders.c which is released under LGPL-2.1-or-later
// https://github.com/mpv-player/mpv/blob/master/video/out/gpu/user_shaders.h

// String utilities (bstr compatible implementations)
bstr ofxAnime4K::bstrStrip(bstr str) {
    while (str.len > 0 && isspace(str.start[0])) {
        str.start++;
        str.len--;
    }
    while (str.len > 0 && isspace(str.start[str.len - 1])) {
        str.len--;
    }
    return str;
}

bstr ofxAnime4K::bstrSplitChar(bstr& str, char delim) {
    for (size_t i = 0; i < str.len; i++) {
        if (str.start[i] == delim) {
            bstr result = make_bstr(str.start, i);
            str.start += i + 1;
            str.len -= i + 1;
            return result;
        }
    }
    bstr result = str;
    str.len = 0;
    return result;
}

bool ofxAnime4K::bstrEatStart(bstr& str, const char* prefix) {
    size_t plen = strlen(prefix);
    if (str.len >= plen && memcmp(str.start, prefix, plen) == 0) {
        str.start += plen;
        str.len -= plen;
        return true;
    }
    return false;
}

bool ofxAnime4K::bstrEatEnd(bstr& str, const char* suffix) {
    size_t slen = strlen(suffix);
    if (str.len >= slen && memcmp(str.start + str.len - slen, suffix, slen) == 0) {
        str.len -= slen;
        return true;
    }
    return false;
}

bool ofxAnime4K::bstrEquals(bstr str, const char* cmp) {
    size_t clen = strlen(cmp);
    return str.len == clen && memcmp(str.start, cmp, clen) == 0;
}

bstr ofxAnime4K::bstrGetLine(bstr& str) {
    for (size_t i = 0; i < str.len; i++) {
        if (str.start[i] == '\n') {
            bstr result = make_bstr(str.start, i);
            str.start += i + 1;
            str.len -= i + 1;
            return result;
        }
    }
    bstr result = str;
    str.len = 0;
    return result;
}

std::string ofxAnime4K::bstrToString(bstr str) {
    return std::string(str.start, str.len);
}

// RPN expression parser (from mpv user_shaders.c)
bool ofxAnime4K::parseRPNSizeExpr(const std::string& line, szexp out[MAX_SZEXP_SIZE]) {
    int pos = 0;
    bstr bline = make_bstr(line.c_str(), line.length());

    while (bline.len > 0) {
        bstr word = bstrStrip(bstrSplitChar(bline, ' '));
        if (word.len == 0) continue;

        if (pos >= MAX_SZEXP_SIZE) return false;

        szexp* exp = &out[pos++];

		auto act_len = std::min(word.len, sizeof(exp->varname_buf) - 1);

        // Check for variable width/height
        if (bstrEatEnd(word, ".w") || bstrEatEnd(word, ".width")) {
            exp->tag = SZEXP_VAR_W;
			std::string tmp(word.start, act_len);
			memcpy(exp->varname_buf, tmp.c_str(), tmp.size()+1);
			continue;
        }

        if (bstrEatEnd(word, ".h") || bstrEatEnd(word, ".height")) {
            exp->tag = SZEXP_VAR_H;
			std::string tmp(word.start, act_len);
			memcpy(exp->varname_buf, tmp.c_str(), tmp.size()+1);
			continue;
        }

        // Check for operators
        if (word.len == 1) {
            switch (word.start[0]) {
            case '+': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_ADD; continue;
            case '-': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_SUB; continue;
            case '*': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_MUL; continue;
            case '/': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_DIV; continue;
            case '%': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_MOD; continue;
            case '!': exp->tag = SZEXP_OP1; exp->val.op = SZEXP_OP_NOT; continue;
            case '>': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_GT; continue;
            case '<': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_LT; continue;
            case '=': exp->tag = SZEXP_OP2; exp->val.op = SZEXP_OP_EQ; continue;
            }
        }

        // Check for numeric constant
        if (isdigit(word.start[0]) || word.start[0] == '-') {
            exp->tag = SZEXP_CONST;
            std::string numStr = bstrToString(word);
            exp->val.cval = std::stof(numStr);
            continue;
        }

        // Unknown expression
        return false;
    }

    return true;
}

// Evaluate RPN expression (from mpv user_shaders.c)
bool ofxAnime4K::evalSizeExpr(const szexp expr[MAX_SZEXP_SIZE], float& result,
    const std::map<std::string, ofVec2f>& textureSizes) {
    float stack[MAX_SZEXP_SIZE] = { 0 };
    int idx = 0;

    for (int i = 0; i < MAX_SZEXP_SIZE; i++) {
        switch (expr[i].tag) {
        case SZEXP_END:
            if (idx != 1) {
                ofLogError("ofxAnime4K") << "Malformed stack after RPN expression";
                return false;
            }
            result = stack[0];
            return true;

        case SZEXP_CONST:
            if (idx >= MAX_SZEXP_SIZE) return false;
            stack[idx++] = expr[i].val.cval;
            break;

        case SZEXP_OP1:
            if (idx < 1) {
                ofLogError("ofxAnime4K") << "Stack underflow in RPN expression";
                return false;
            }
            switch (expr[i].val.op) {
            case SZEXP_OP_NOT: stack[idx - 1] = !stack[idx - 1]; break;
            default: return false;
            }
            break;

        case SZEXP_OP2:
            if (idx < 2) {
                ofLogError("ofxAnime4K") << "Stack underflow in RPN expression";
                return false;
            }
            {
                float op2 = stack[--idx];
                float op1 = stack[--idx];
                float res = 0.0f;
                switch (expr[i].val.op) {
                case SZEXP_OP_ADD: res = op1 + op2; break;
                case SZEXP_OP_SUB: res = op1 - op2; break;
                case SZEXP_OP_MUL: res = op1 * op2; break;
                case SZEXP_OP_DIV: res = op1 / op2; break;
                case SZEXP_OP_MOD: res = fmodf(op1, op2); break;
                case SZEXP_OP_GT:  res = op1 > op2 ? 1.0f : 0.0f; break;
                case SZEXP_OP_LT:  res = op1 < op2 ? 1.0f : 0.0f; break;
                case SZEXP_OP_EQ:  res = op1 == op2 ? 1.0f : 0.0f; break;
                default: return false;
                }
                if (!std::isfinite(res)) {
                    ofLogError("ofxAnime4K") << "Illegal operation in RPN expression";
                    return false;
                }
                stack[idx++] = res;
            }
            break;

        case SZEXP_VAR_W:
        case SZEXP_VAR_H: {
			std::string varname = expr[i].varname_buf;
			varname = varname.substr(0, varname.size() - 2);
            auto it = textureSizes.find(varname);
            if (it == textureSizes.end()) {
                ofLogError("ofxAnime4K") << "Variable " << varname << " not found";
                return false;
            }
            float value = (expr[i].tag == SZEXP_VAR_W) ? it->second.x : it->second.y;
            stack[idx++] = value;
            break;
        }
        }
    }

    return true;
}

// Parse hook (adapted from mpv user_shaders.c parse_hook)
bool ofxAnime4K::parseHook(bstr& body, gl_user_shader_hook& hook) {
    // Parse headers
    while (true) {
        bstr line = bstrStrip(bstrGetLine(body));

        // Check for magic line
        if (!bstrEatStart(line, "//!")) {
            // Put the line back
            if (body.len > 0) {
                body.start -= line.len + 1;
                body.len += line.len + 1;
            }
            break;
        }

        // Parse commands
        if (bstrEatStart(line, "HOOK")) {
            std::string hookName = bstrToString(bstrStrip(line));
            if (!hookName.empty()) {
                hook.hook_tex.push_back(hookName);
            }
            continue;
        }

        if (bstrEatStart(line, "BIND")) {
            std::string bindName = bstrToString(bstrStrip(line));
            if (!bindName.empty()) {
                hook.bind_tex.push_back(bindName);
            }
            continue;
        }

        if (bstrEatStart(line, "SAVE")) {
            hook.save_tex = bstrToString(bstrStrip(line));
            continue;
        }

        if (bstrEatStart(line, "DESC")) {
            hook.pass_desc = bstrToString(bstrStrip(line));
            continue;
        }

        if (bstrEatStart(line, "WIDTH")) {
            std::string widthExpr = bstrToString(bstrStrip(line));
            if (!parseRPNSizeExpr(widthExpr, hook.width)) {
                ofLogError("ofxAnime4K") << "Error parsing WIDTH: " << widthExpr;
                return false;
            }
            continue;
        }

        if (bstrEatStart(line, "HEIGHT")) {
            std::string heightExpr = bstrToString(bstrStrip(line));
            if (!parseRPNSizeExpr(heightExpr, hook.height)) {
                ofLogError("ofxAnime4K") << "Error parsing HEIGHT: " << heightExpr;
                return false;
            }
            continue;
        }

        if (bstrEatStart(line, "WHEN")) {
            std::string whenExpr = bstrToString(bstrStrip(line));
            if (!parseRPNSizeExpr(whenExpr, hook.cond)) {
                ofLogError("ofxAnime4K") << "Error parsing WHEN: " << whenExpr;
                return false;
            }
            continue;
        }

        if (bstrEatStart(line, "COMPONENTS")) {
            std::string compStr = bstrToString(bstrStrip(line));
            hook.components = std::stoi(compStr);
            continue;
        }

        if (bstrEatStart(line, "OFFSET")) {
            line = bstrStrip(line);
            if (bstrEquals(line, "ALIGN")) {
                hook.align_offset = true;
            }
            else {
                std::string offsetStr = bstrToString(line);
                std::istringstream iss(offsetStr);
                iss >> hook.offset.t[0] >> hook.offset.t[1];
            }
            continue;
        }

        if (bstrEatStart(line, "COMPUTE")) {
            ofLogWarning("ofxAnime4K") << "COMPUTE shaders not supported in OpenGL 2.1";
            continue;
        }

        ofLogWarning("ofxAnime4K") << "Unrecognized command: " << bstrToString(line);
    }

    // Extract shader body (everything until next //!)
    const char* bodyStart = body.start;
    size_t bodyLen = 0;

    for (size_t i = 0; i < body.len; i++) {
        if (i + 3 <= body.len &&
            body.start[i] == '/' &&
            body.start[i + 1] == '/' &&
            body.start[i + 2] == '!') {
            bodyLen = i;
            body.start += i;
            body.len -= i;
            break;
        }
    }

    if (bodyLen == 0) {
        bodyLen = body.len;
        body.len = 0;
    }

    hook.pass_body = std::string(bodyStart, bodyLen);

    return !hook.hook_tex.empty();
}

// Parse entire shader file
bool ofxAnime4K::parseShaderFile(const std::string& content) {
    // Find first header
    size_t pos = content.find("//!");
    if (pos == std::string::npos) {
        ofLogError("ofxAnime4K") << "No shader headers found";
        return false;
    }

    bstr shader = make_bstr(content.c_str() + pos, content.length() - pos);

    std::vector<gl_user_shader_hook> hooks;

    // Parse all hooks
    while (shader.len > 0) {
        gl_user_shader_hook hook;
        if (!parseHook(shader, hook)) {
            ofLogError("ofxAnime4K") << "Failed to parse hook";
            return false;
        }
        hooks.push_back(hook);
    }

    if (hooks.empty()) {
        ofLogError("ofxAnime4K") << "No hooks found in shader";
        return false;
    }

    // Compile all hooks into passes
    passes.clear();
    for (const auto& hook : hooks) {
        ShaderPass pass;
        if (!compilePass(hook, pass)) {
            ofLogError("ofxAnime4K") << "Failed to compile pass: " << hook.pass_desc;
            return false;
        }
        passes.push_back(pass);
    }

    ofLogNotice("ofxAnime4K") << "Successfully loaded " << passes.size() << " passes";
    return true;
}

// Generate vertex shader for texture rendering
std::string ofxAnime4K::generateVertexShader() {
    return R"(
#version 120
varying vec2 vTexCoord;

void main() {
    vTexCoord = gl_MultiTexCoord0.xy; 
    gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; 
}
)";
}

// Preprocess shader body to convert mpv format to standard GLSL
std::string ofxAnime4K::preprocessShaderBody(const std::string& body,
    const std::vector<std::string>& bindTextures) {
    std::string processed = body;

    // Replace #define statements for texture access macros
    for (const auto& texName : bindTextures) {
        // Look for #define go_X patterns and convert them
        std::string definePattern = "#define go_";
        size_t pos = 0;
        while ((pos = processed.find(definePattern, pos)) != std::string::npos) {
            size_t endLine = processed.find('\n', pos);
            if (endLine == std::string::npos) endLine = processed.length();

            std::string defineLine = processed.substr(pos, endLine - pos);

            // Extract the texture function being defined
            // Example: #define go_0(x_off, y_off) (MAIN_texOff(vec2(x_off, y_off)))
            // or: #define go_0(x_off, y_off) (max((conv2d_tf_texOff(vec2(x_off, y_off))), 0.0))

            size_t parenPos = defineLine.find('(');
            size_t texPos = defineLine.find(texName + "_texOff");

            if (texPos != std::string::npos) {
                // Replace the whole line with a proper GLSL function
                std::string macroName = defineLine.substr(8, parenPos - 8); // "go_0"

                // Build replacement function
                std::string replacement = "#define " + macroName + "(x_off, y_off) ";

                // Build texture sample expression
                std::string textureSample = "texture2D(" + texName + "_sampler, " + texName + "_pos + vec2(x_off, y_off) * " + texName + "_pt)";

                // Linearize input from MAIN texture
                if (texName == "MAIN") {
                    textureSample = "srgb_to_linear(" + textureSample + ")";
                }

                // Check if there's a max() wrapper
                if (defineLine.find("max(-(") != std::string::npos) {
                    // go_1 pattern: max(-(texture), 0.0)
                    replacement += "(max(-(" + textureSample + "), 0.0))";
                }
                else if (defineLine.find("max(") != std::string::npos) {
                    // go_0 pattern: max(texture, 0.0)
                    replacement += "(max((" + textureSample + "), 0.0))";
                }
                else {
                    // No max wrapper
                    replacement += "(" + textureSample + ")";
                }

                processed.replace(pos, endLine - pos, replacement);
                pos += replacement.length();
            }
            else {
                pos = endLine;
            }
        }

        // Also handle direct texture access functions
        std::string texFunc = texName + "_tex";
        pos = 0;
        while ((pos = processed.find(texFunc + "(", pos)) != std::string::npos) {
            // Find the matching closing parenthesis
            int depth = 1;
            size_t start = pos + texFunc.length() + 1;
            size_t end = start;

            while (end < processed.length() && depth > 0) {
                if (processed[end] == '(') depth++;
                else if (processed[end] == ')') depth--;
                if (depth > 0) end++;
            }

            if (depth == 0) {
                std::string arg = processed.substr(start, end - start);
                std::string replacement = "texture2D(" + texName + "_sampler, " + arg + ")";

                // Linearize MAIN texture access
                if (texName == "MAIN") {
                    replacement = "srgb_to_linear(" + replacement + ")";
                }

                processed.replace(pos, end - pos + 1, replacement);
                pos += replacement.length();
            }
            else {
                pos++;
            }
        }

        // Handle _texOff patterns that weren't in #define
        std::string texOff = texName + "_texOff";
        pos = 0;
        while ((pos = processed.find(texOff, pos)) != std::string::npos) {
            // This shouldn't happen if #defines are handled correctly, but just in case
            pos += texOff.length();
        }
    }

    return processed;
}

// Generate fragment shader
std::string ofxAnime4K::generateFragmentShader(const gl_user_shader_hook& hook) {
    std::stringstream ss;

    ss << "#version 120\n\n";

    // Declare uniforms for bound textures
    for (const auto& texName : hook.bind_tex) {
        ss << "uniform sampler2D " << texName << "_sampler;\n";
        ss << "uniform vec2 " << texName << "_size;\n";
        ss << "uniform vec2 " << texName << "_pt;\n";
        ss << "vec2 " << texName << "_pos;\n";
    }

    ss << "\nvarying vec2 vTexCoord;\n\n";

    // Add linearization function (sRGB to linear)
    ss << "// sRGB to linear color space\n";
    ss << "vec4 srgb_to_linear(vec4 color) {\n";
    ss << "    vec3 rgb = color.rgb;\n";
    ss << "    rgb = mix(rgb / 12.92,\n";
    ss << "              pow((rgb + 0.055) / 1.055, vec3(2.4)),\n";
    ss << "              step(0.04045, rgb));\n";
    ss << "    return vec4(rgb, color.a);\n";
    ss << "}\n\n";

    // Add delinearization function (linear to sRGB)
    ss << "// Linear to sRGB color space\n";
    ss << "vec4 linear_to_srgb(vec4 color) {\n";
    ss << "    vec3 rgb = color.rgb;\n";
    ss << "    rgb = mix(rgb * 12.92,\n";
    ss << "              pow(rgb, vec3(1.0/2.4)) * 1.055 - 0.055,\n";
    ss << "              step(0.0031308, rgb));\n";
    ss << "    return vec4(rgb, color.a);\n";
    ss << "}\n\n";

    // Add preprocessed shader body
    std::string processedBody = preprocessShaderBody(hook.pass_body, hook.bind_tex);
    ss << processedBody << "\n\n";

    // Main function
    ss << "void main() {\n";

    // Set up position variables for bound textures
    for (const auto& texName : hook.bind_tex) {
        ss << "    " << texName << "_pos = vTexCoord;\n";
    }

    // Call hook() in linear color space
    ss << "    vec4 result = hook();\n";

    // For the final pass (Depth-to-Space), convert back to sRGB
    // For intermediate passes, keep in linear space
    if (hook.save_tex == "MAIN") {
        ss << "    gl_FragColor = linear_to_srgb(result);\n";
    }
    else {
        ss << "    gl_FragColor = result;\n";
    }

    ss << "}\n";

    return ss.str();
}

// Compile a hook into an executable pass
bool ofxAnime4K::compilePass(const gl_user_shader_hook& hook, ShaderPass& pass) {
    pass.save_name = hook.save_tex;
    pass.bind_textures = hook.bind_tex;
    pass.pass_desc = hook.pass_desc;

    // Copy size expressions for later evaluation
    memcpy(pass.width_expr, hook.width, sizeof(szexp) * MAX_SZEXP_SIZE);
    memcpy(pass.height_expr, hook.height, sizeof(szexp) * MAX_SZEXP_SIZE);

    // Check if this is the final pass (saves to MAIN)
    pass.is_final_pass = (hook.save_tex == "MAIN");

    // Generate and compile shaders
    std::string vertexSrc = generateVertexShader();
    std::string fragmentSrc = generateFragmentShader(hook);

    pass.shader.setupShaderFromSource(GL_VERTEX_SHADER, vertexSrc);
    pass.shader.setupShaderFromSource(GL_FRAGMENT_SHADER, fragmentSrc);
    pass.shader.linkProgram();

    if (!pass.shader.isLoaded()) {
        ofLogError("ofxAnime4K") << "Failed to compile shader for pass: " << hook.pass_desc;
        return false;
    }

    ofLogNotice("ofxAnime4K") << "Compiled pass: " << hook.pass_desc << " frag : " << fragmentSrc << " vert : " << vertexSrc;
    return true;
}

// Constructor
ofxAnime4K::ofxAnime4K() : upscaleFactor(2), isSetup(false) {
}

// Destructor
ofxAnime4K::~ofxAnime4K() {
    savedTextures.clear();
}

// Setup shader from file
bool ofxAnime4K::setupShader(const std::string& shaderPath) {
    ofBuffer buffer = ofBufferFromFile(shaderPath);
    if (buffer.size() == 0) {
        ofLogError("ofxAnime4K") << "Failed to load shader file: " << shaderPath;
        return false;
    }

    std::string content = buffer.getText();

    if (!parseShaderFile(content)) {
        return false;
    }

    isSetup = true;
    return true;
}

// Setup FBOs for intermediate passes
void ofxAnime4K::setupFBOs(int inputWidth, int inputHeight) {
    // Clear old saved textures
    savedTextures.clear();

	auto arb = ofGetUsingArbTex();
	if (arb) {
		ofDisableArbTex();
	}

    // Create texture size map for expression evaluation
    std::map<std::string, ofVec2f> textureSizes;
    textureSizes["MAIN"] = ofVec2f(inputWidth, inputHeight);
    textureSizes["HOOKED"] = ofVec2f(inputWidth, inputHeight);

    //ofLogNotice("ofxAnime4K") << "Setting up FBOs for input size: " << inputWidth << "x" << inputHeight;

    // Setup FBOs for each pass
    for (size_t i = 0; i < passes.size(); i++) {
        ShaderPass& pass = passes[i];

        // Try to evaluate size expressions
        float w = inputWidth;
        float h = inputHeight;

        bool widthEvaluated = evalSizeExpr(pass.width_expr, w, textureSizes);
        bool heightEvaluated = evalSizeExpr(pass.height_expr, h, textureSizes);

        if (!widthEvaluated || !heightEvaluated) {
            // Fallback logic for size calculation
            ofLogWarning("ofxAnime4K") << "Failed to evaluate size expression for pass " << i;

            // Check if this is the final upscaling pass (Depth-to-Space)
            if (pass.pass_desc.find("Depth-to-Space") != std::string::npos ||
                (i == passes.size() - 1 && pass.is_final_pass)) {
                w = inputWidth * upscaleFactor;
                h = inputHeight * upscaleFactor;
                ofLogNotice("ofxAnime4K") << "  Detected Depth-to-Space pass, using " << upscaleFactor << "x upscale";
            }
        }

		int finalW = (int)w;
        int finalH = (int)h;

        if (!pass.fbo.isAllocated() || finalW != (int)pass.fbo.getWidth() || finalH != (int)pass.fbo.getHeight()) {
            if (pass.fbo.isAllocated()) {
                pass.fbo.clear();
            }

            // Allocate FBO with proper texture settings
            ofFboSettings settings;
            settings.width = finalW;
            settings.height = finalH;
            settings.internalformat = GL_RGBA16F;  // Half float for better precision and color accuracy
            settings.textureTarget = GL_TEXTURE_2D;
            settings.minFilter = GL_LINEAR;  // Linear filtering
            settings.maxFilter = GL_LINEAR;
            settings.wrapModeHorizontal = GL_CLAMP_TO_EDGE;
            settings.wrapModeVertical = GL_CLAMP_TO_EDGE;
            settings.numSamples = 0;
            settings.numColorbuffers = 1;

            pass.fbo.allocate(settings);

            // Ensure texture settings are applied
            pass.fbo.getTexture().setTextureMinMagFilter(GL_LINEAR, GL_LINEAR);

            ofLogNotice("ofxAnime4K") << "  Pass " << i << " (" << pass.pass_desc << "): "
                << finalW << "x" << finalH
                << " -> " << (pass.save_name.empty() ? "MAIN" : pass.save_name);
        }
        pass.width_result = finalW;
        pass.height_result = finalH;

        // Save texture reference
        if (!pass.save_name.empty() && pass.save_name != "MAIN") {
            savedTextures[pass.save_name] = &pass.fbo;
            textureSizes[pass.save_name] = ofVec2f(finalW, finalH);
        }

    }

	if (arb) {
		ofEnableArbTex();
	}
}

// Execute the shader pipeline
void ofxAnime4K::executePipeline(const ofTexture& inputTex, ofFbo& outputFbo) {
    if (!isSetup || passes.empty()) {
        ofLogError("ofxAnime4K") << "Shader not setup";
        return;
    }

    // Setup texture map
    std::map<std::string, const ofTexture*> textures;
    textures["MAIN"] = &inputTex;
    textures["HOOKED"] = &inputTex;

    // Disable blending and alpha for accurate color processing
    ofPushStyle();
    ofDisableAlphaBlending();
    ofSetColor(255, 255, 255, 255);

    // Save current GL states
    GLint oldViewport[4];
    glGetIntegerv(GL_VIEWPORT, oldViewport);

    // Execute each pass
    for (size_t i = 0; i < passes.size(); i++) {
        ShaderPass& pass = passes[i];

        ofFbo* targetFbo = pass.is_final_pass ? &outputFbo : &pass.fbo;

        // Set correct viewport for this pass
        glViewport(0, 0, targetFbo->getWidth(), targetFbo->getHeight());

        targetFbo->begin();
        ofClear(0, 0, 0, 0);

        pass.shader.begin();

        // Bind required textures with proper settings
        int texUnit = 0;
        for (const auto& texName : pass.bind_textures) {
            auto it = textures.find(texName);
            if (it != textures.end()) {
                const ofTexture* tex = it->second;

                // Set texture parameters for accurate sampling
                glActiveTexture(GL_TEXTURE0 + texUnit);
                glBindTexture(GL_TEXTURE_2D, tex->getTextureData().textureID);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

                pass.shader.setUniformTexture(texName + "_sampler", *tex, texUnit);
                pass.shader.setUniform2f(texName + "_size", (float)tex->getWidth(), (float)tex->getHeight());
                pass.shader.setUniform2f(texName + "_pt", 1.0f / (float)tex->getWidth(), 1.0f / (float)tex->getHeight());
                texUnit++;
            }
            else {
                ofLogWarning("ofxAnime4K") << "Texture not found: " << texName;
            }
        }

        // Draw fullscreen quad with correct coordinates
        ofMesh quad;
        quad.setMode(OF_PRIMITIVE_TRIANGLE_STRIP);
        quad.addVertex(ofVec3f(0, 0, 0));
        quad.addVertex(ofVec3f(targetFbo->getWidth(), 0, 0));
        quad.addVertex(ofVec3f(0, targetFbo->getHeight(), 0));
        quad.addVertex(ofVec3f(targetFbo->getWidth(), targetFbo->getHeight(), 0));
        quad.addTexCoord(ofVec2f(0, 0));
        quad.addTexCoord(ofVec2f(1, 0));
        quad.addTexCoord(ofVec2f(0, 1));
        quad.addTexCoord(ofVec2f(1, 1));
        quad.draw();

        pass.shader.end();
        targetFbo->end();

        // Save texture for next passes
        if (!pass.save_name.empty() && pass.save_name != "MAIN") {
            textures[pass.save_name] = &pass.fbo.getTexture();
        }
    }

    // Restore GL states
    glViewport(oldViewport[0], oldViewport[1], oldViewport[2], oldViewport[3]);
    ofPopStyle();
}

// Draw upscaled texture
void ofxAnime4K::drawUpscale(const ofTexture& inputTex, float x, float y, float w, float h) {
    if (!isSetup) {
        ofLogError("ofxAnime4K") << "Shader not setup";
        return;
    }

	if (inputTex.getTextureData().textureTarget != GL_TEXTURE_2D) {
		ofLogError("ofxAnime4K") << "Input texture must be GL_TEXTURE_2D";
		return;
	}

    int inputW = inputTex.getWidth();
    int inputH = inputTex.getHeight();

    // Setup FBOs if needed
    setupFBOs(inputW, inputH);

    // Create output FBO with proper settings
    if (!outputFbo.isAllocated()) {
        ofFboSettings settings;
        settings.width = inputW * upscaleFactor;
        settings.height = inputH * upscaleFactor;
        settings.internalformat = GL_RGBA16F;  // Half float for color accuracy
        settings.textureTarget = GL_TEXTURE_2D;
        settings.minFilter = GL_LINEAR;
        settings.maxFilter = GL_LINEAR;
        settings.wrapModeHorizontal = GL_CLAMP_TO_EDGE;
        settings.wrapModeVertical = GL_CLAMP_TO_EDGE;
        settings.numSamples = 0;
        settings.numColorbuffers = 1;

        outputFbo.allocate(settings);
        outputFbo.getTexture().setTextureMinMagFilter(GL_LINEAR, GL_LINEAR);
    }

    // Execute pipeline
    executePipeline(inputTex, outputFbo);

    // Draw result with proper blending
    ofPushStyle();
    ofSetColor(255, 255, 255, 255);
    ofEnableAlphaBlending();
    outputFbo.draw(x, y, w, h);
    ofPopStyle();
}

// Get debug info
std::string ofxAnime4K::getDebugInfo() const {
    std::stringstream ss;
    ss << "ofxAnime4K Debug Info:\n";
    ss << "  Setup: " << (isSetup ? "Yes" : "No") << "\n";
    ss << "  Passes: " << passes.size() << "\n";
    ss << "  Upscale Factor: " << upscaleFactor << "x\n";
    ss << "\nPass Details:\n";
    for (size_t i = 0; i < passes.size(); i++) {
        ss << "  [" << i << "] " << passes[i].pass_desc << "\n";
        ss << "      Save: " << (passes[i].save_name.empty() ? "MAIN" : passes[i].save_name) << "\n";
        ss << "      Size: " << passes[i].width_result << "x" << passes[i].height_result << "\n";
        ss << "      Binds: ";
        for (size_t j = 0; j < passes[i].bind_textures.size(); j++) {
            if (j > 0) ss << ", ";
            ss << passes[i].bind_textures[j];
        }
        ss << "\n";
        ss << "      Final: " << (passes[i].is_final_pass ? "Yes" : "No") << "\n";
    }
    return ss.str();
}

void ofxAnime4K::debugDraw()
{
    if (passes.empty()) {
        return;
    }
    const float w = (float)ofGetWidth() / (float)passes.size();
    for (size_t i = 0; i < passes.size(); i++) {
        ShaderPass& pass = passes[i];
        ofFbo* targetFbo = pass.is_final_pass ? &outputFbo : &pass.fbo;
        if (targetFbo) {
            targetFbo->getTexture().draw(i * w, 0, w, w);
        }
    }
}
