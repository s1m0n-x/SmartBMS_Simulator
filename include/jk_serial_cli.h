#ifndef JK_SERIAL_CLI_H
#define JK_SERIAL_CLI_H

#include <Arduino.h>

class SerialCLI {
public:
    SerialCLI();
    void init();
    void update();
    void printHelp();
    void printStatus();
    void printInfo();

private:
    char rx_buffer[128];
    uint8_t rx_index;

    void printJson();
    void parseAndExecute(char* cmd_line);
};

extern SerialCLI* g_serialCli;
#define serialCli (*g_serialCli)

#endif // JK_SERIAL_CLI_H
