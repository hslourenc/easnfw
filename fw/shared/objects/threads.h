/**
 * @file threads.h
 * @brief Declare shared firmware worker threads.
 */
#ifndef EASNFW_THREADS_H
#define EASNFW_THREADS_H

#include <stdbool.h>

/**
 * @brief Prepare parser state and queues before receiving UART data.
 *
 * @return 0 on success, or a negative error code.
 */
int ifl_parser_thread_prepare(void);

/**
 * @brief Run the IFL Frame Parser Thread after the initialization gate opens.
 *
 * @param arg1 Pointer to the IFL startup gate.
 * @param arg2 Unused.
 * @param arg3 Unused.
 */
void ifl_parser_thread_entry(void *arg1, void *arg2, void *arg3);

/**
 * @brief Run the IFL Command RX Thread after the initialization gate opens.
 *
 * @param arg1 Pointer to the IFL startup gate.
 * @param arg2 Unused.
 * @param arg3 Unused.
 */
void ifl_command_rx_thread_entry(void *arg1, void *arg2, void *arg3);

/**
 * @brief Run the IFL Command TX Thread after the initialization gate opens.
 *
 * @param arg1 Pointer to the IFL startup gate.
 * @param arg2 Unused.
 * @param arg3 Unused.
 */
void ifl_command_tx_thread_entry(void *arg1, void *arg2, void *arg3);

/**
 * @brief Start the Error Handling Thread.
 *
 * @return 0 on success, or a negative error code.
 */
int error_handling_thread_start(void);

/**
 * @brief Check whether the Error Handling Thread is still running.
 *
 * @return True if the thread is running.
 */
bool error_handling_thread_running(void);

#endif
