#pragma once
#include <Arduino.h>

class DalySerialCLI {
public:
    void init();
    void update();

private:
    void printHelp();
    void printStatus();
    void printJson();
    void parseAndExecute(char* cmd_line);
    void parseAndExecuteInner(char* cmd_line);

    char rx_buffer[128];
    uint8_t rx_index = 0;
    bool alarm_test_mode = false;
};

extern DalySerialCLI* g_dalyCli;
#define dalyCli (*g_dalyCli)
