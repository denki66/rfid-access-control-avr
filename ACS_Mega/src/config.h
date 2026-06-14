#pragma once

// --- ЭКРАН ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

// --- ПИНЫ ИСПОЛНИТЕЛЬНЫХ УСТРОЙСТВ  ---
#define PIN_SERVO A3      
#define PIN_ALARM_LED 11
#define PIN_ALARM_SND 13  

// --- ПИНЫ КЛАВИАТУРЫ 4x3  ---
#define PIN_KP_R1 35
#define PIN_KP_R2 37
#define PIN_KP_R3 39
#define PIN_KP_R4 41
#define PIN_KP_C1 43
#define PIN_KP_C2 45
#define PIN_KP_C3 47

// --- ИНТЕРФЕЙСЫ СВЯЗИ ---
#define TERMINAL_IN Serial1  // Сюда идут Rx/Tx от первой Nano
#define TERMINAL_OUT Serial2 // Сюда идут Rx/Tx от второй Nano
#define DEBUG_PORT Serial    // Для отладки в терминал