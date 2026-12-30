#pragma once
#include <Arduino.h>

class AntSerialCLI {
public:
    void init();
    void update();

private:
    void printHelp();
    void printStatus();
    void parseAndExecute(char* cmd_line);
    void parseAndExecuteInner(char* cmd_line);

    char rx_buffer[128];
    uint8_t rx_index = 0;
    bool alarm_test_mode = false;
    bool warning_test_mode = false;
    bool bat_test_mode = false;
    bool chg_test_mode = false;
    bool dsg_test_mode = false;
    bool bal_test_mode = false;
    void printJson();
};

extern AntSerialCLI* g_antCli;
#define antCli (*g_antCli)
