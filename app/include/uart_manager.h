#ifndef UART_MANAGER_H
#define UART_MANAGER_H

void uart_manager_init(void);

void uart_send_char(char c);

void uart_send_string(const char *str);

#endif