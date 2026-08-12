#pragma once
#include <SFML/Graphics.hpp>

// ============================================================================
// Particle Structures
// ============================================================================

// Blooming flower particle spawned when clicking on Totoro
struct FlowerParticle {
    sf::Vector2f position;
    float scale       = 0.1f;
    float maxScale    = 1.0f;
    float rotation    = 0.0f;
    float alpha       = 255.0f;
    float lifetime    = 0.75f;
    float maxLifetime = 0.75f;
    sf::Color petalColor{255, 182, 193};  
    sf::Color centerColor{255, 225, 100}; 
};

// Susuwatari (Soot Sprite) particle triggered by music beat detection
struct SootSprite {
    sf::Vector2f position;
    sf::Vector2f velocity;
    float size        = 10.0f;
    float alpha       = 255.0f;
    float lifetime    = 1.8f;
    float maxLifetime = 1.8f;
    float wigglePhase = 0.0f;
    sf::Color starColor{255, 255, 255}; 
};

// Raindrop particle falling during weather rain state
struct RainDrop {
    sf::Vector2f position;
    float length = 12.0f;
    float speed  = 400.0f;
    float alpha  = 200.0f;
};

// Rain splash droplet spawned on collision with Totoro/leaf umbrella
struct RainSplash {
    sf::Vector2f position;
    sf::Vector2f velocity;
    float lifetime    = 0.18f;
    float maxLifetime = 0.18f;
    float size        = 1.5f;
};