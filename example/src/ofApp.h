#pragma once

#include "ofMain.h"
#include "ofxAnime4K.h"

class ofApp : public ofBaseApp {
public:
    void setup();
    void update();
    void draw();
    void keyPressed(int key);
    
private:
    ofImage inputImage;
    ofxAnime4K anime4k;
    
    bool showOriginal = false;
	bool debugDraw = false;
};
