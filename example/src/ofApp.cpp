#include "ofApp.h"

void ofApp::setup() {
    ofSetWindowTitle("ofxAnime4K Example");
    ofSetFrameRate(60);
    
    ofDisableArbTex(); // need this for proper texture sampling
    inputImage.load("Earnest_dog_in_the_grass_(Unsplash).jpg");
	anime4k.setupShader("shaders/Anime4K_Upscale_GAN_x2_S.glsl");
}

void ofApp::update() {
}

void ofApp::draw() {
    ofBackground(0);
    
    if (!inputImage.isAllocated()) {
        ofDrawBitmapString("Failed to load image.", 20, 20);
        return;
    }
    
    if (showOriginal) {
        inputImage.draw(0, 0, ofGetWidth(), ofGetHeight());

        ofPushStyle();
        ofSetColor(255, 255, 0);
        ofDrawBitmapString("Original: " + ofToString(inputImage.getWidth()) + "x" + ofToString(inputImage.getHeight()), 20, 20);
        ofPopStyle();
    } else {
        anime4k.drawUpscale(inputImage.getTexture(), 0, 0, ofGetWidth(), ofGetHeight());
        
        ofPushStyle();
        ofSetColor(0, 255, 0);
        ofDrawBitmapString("Upscaled : " + 
                          ofToString(inputImage.getWidth() * 2) + "x" + 
                          ofToString(inputImage.getHeight() * 2), 20, 20);
        ofPopStyle();
    }
	if (debugDraw) {
		anime4k.debugDraw();
		ofDrawBitmapString(anime4k.getDebugInfo(), 300, 20);
	}
    
    ofPushStyle();
    ofSetColor(255);
    ofDrawBitmapString("SPACE: Toggle original/upscaled", 20, ofGetHeight() - 40);
	ofDrawBitmapString("D: Toggle debug info", 20, ofGetHeight() - 20);
    ofDrawBitmapString("FPS: " + ofToString(ofGetFrameRate(), 1), 20, 40);
    ofPopStyle();
}

void ofApp::keyPressed(int key) {
    if (key == ' ') {
        showOriginal = !showOriginal;
    }
	if (key == 'd' || key == 'D') {
		debugDraw = !debugDraw;
	}
}
