# ofxAnime4K

Real-time GLSL upscaler addon for openFrameworks based on [Anime4K](https://github.com/bloc97/Anime4K) and [mpv](https://github.com/mpv-player/mpv)

Tested on openFrameworks 0.12.1 on macOS and Windows.

---

## Usage

### 0. Copy shader file to `bin/data`
In `shaders` directory, some of the GLSL shaders from Anime4K is included.
To use this in your app, please copy these `*.glsl` files to `yourApp/bin/data` directory.
Theoretically, any MPV compatible shaders should work as well in https://github.com/iwalton3/default-shader-pack .

### 1. Load an image and the shader

```cpp
void ofApp::setup() {
    ofSetFrameRate(60);
    ofDisableArbTex();                           // important for proper sampling
    inputImage.load("Earnest_dog_in_the_grass_(Unsplash).jpg");
    anime4k.setupShader("shaders/Anime4K_Upscale_GAN_x2_S.glsl"); // please make sure this glsl file is copied into your `bin/data` directory.
}
```
Note: this photo is shared under CC0 by https://commons.wikimedia.org/wiki/File:Earnest_dog_in_the_grass_(Unsplash).jpg

### 2. Draw upscaled

```cpp
void ofApp::draw() {
    anime4k.drawUpscale(inputImage.getTexture(),
                        0, 0,
                        ofGetWidth(), ofGetHeight());
}
```

`drawUpscale(...)` will:

1. set up FBOs for each parsed pass (if not ready),
2. run the whole pipeline on the input texture,
3. draw the final FBO to your screen. 

### 3. Debug output (optional)

```cpp
if (debugDraw) {
    anime4k.debugDraw();                // shows each pass
    ofDrawBitmapString(anime4k.getDebugInfo(), 300, 20);
}
```

This is useful when your GLSL has multiple `//!HOOK`s and you want to see the intermediate textures. 

---

## Limitations / Notes

* Designed for **GL2.1**: compute shaders in the GLSL (`//!COMPUTE`) are ignored with a warning. 
* Assumes input is **GL_TEXTURE_2D**; it will log an error otherwise. 
* The example hard-codes **2×** upscaling as the common case (Anime4K x2). You can change `upscaleFactor` in the addon if you need to. 

---

## License

- This addon is released under the **LGPLv2.1+** because some of the code are adapted from mpv.
- [Anime4K](https://github.com/bloc97/Anime4K) shader is released under the **MIT License**.
- [mpv](https://github.com/mpv-player/mpv) is released under the **LGPLv2.1+**.
