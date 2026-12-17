/**
 * @file ifl.h
 * @brief Inter-firmware link protocol and transmission interface.
 */
#ifndef EASNFW_IFL_H
#define EASNFW_IFL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Maximum command, acknowledgement or response payload size in bytes. */
#define IFL_MAX_PAYLOAD_SIZE 2048U
/** Size of a command request ID in bytes. */
#define IFL_REQUEST_ID_SIZE 16U
/** Maximum decoded frame size, including header and CRC. */
#define IFL_MAX_DECODED_FRAME_SIZE 2072U
/** Maximum encoded frame size, excluding delimiters. */
#define IFL_MAX_ENCODED_FRAME_SIZE 2081U
/** Maximum transmitted frame size, including both delimiters. */
#define IFL_MAX_WIRE_FRAME_SIZE 2083U
/** Maximum firmware version length in an IFL firmware-information payload. */
#define IFL_FW_VERSION_MAX_SIZE 255U
/** Maximum size of an IFL firmware-information payload. */
#define IFL_FW_INFO_MAX_SIZE (IFL_FW_VERSION_MAX_SIZE + 5U)
/** Size of a version 2 EASNFW-CLOUD connectivity-status payload. */
#define IFL_CLOUD_STATUS_SIZE 16U

/** Frame types used on the inter-firmware link. */
enum ifl_frame_type {
	IFL_FRAME_COMMAND = 0x01,
	IFL_FRAME_ACK = 0x02,
	IFL_FRAME_RESPONSE = 0x03,
};

/** Commands supported by the inter-firmware link. */
enum ifl_command {
	IFL_CMD_FW_INFO = 0x02,
	IFL_CMD_CLOUD_STATUS = 0x03,
	IFL_CMD_STOP_ACQUISITION = 0x04,
	IFL_CMD_DIAGNOSTIC_CONTEXT = 0x05,
	IFL_CMD_MOCK_DELIVERY = 0x06,
	IFL_CMD_DIAGNOSTIC_PUBLISH = 0x07,
	IFL_CMD_FW_RECEIVER = 0x08,
	IFL_CMD_UPDATE_QUIESCE = 0x09,
	IFL_CMD_VERIFICATION = 0xf0,
};

/** Cellular registration state reported by EASNFW-CLOUD. */
enum cloud_connectivity_state {
	CLOUD_CONNECTIVITY_NOT_STARTED,
	CLOUD_CONNECTIVITY_STARTING,
	CLOUD_CONNECTIVITY_SEARCHING,
	CLOUD_CONNECTIVITY_REGISTERED,
	CLOUD_CONNECTIVITY_DENIED,
	CLOUD_CONNECTIVITY_DISCONNECTED,
	CLOUD_CONNECTIVITY_MODEM_ERROR,
};

/** State of the EASNFW-CLOUD power-on payload. */
enum cloud_power_on_state {
	CLOUD_POWER_ON_NOT_QUEUED,
	CLOUD_POWER_ON_PENDING,
	CLOUD_POWER_ON_ACKNOWLEDGED,
};

/** Best-effort source of the most recently synchronized UTC time. */
enum ifl_utc_source {
	IFL_UTC_SOURCE_UNKNOWN,
	IFL_UTC_SOURCE_MODEM,
	IFL_UTC_SOURCE_NTP,
	IFL_UTC_SOURCE_EXTERNAL,
};

/** EASNFW-CLOUD connectivity and UTC status. */
struct cloud_connectivity_status {
	enum cloud_connectivity_state state;
	/** Most recent modem initialization or connection setup error. */
	int32_t error;
	bool utc_valid;
	int64_t utc_ms;
	/** Best-effort source of the most recently synchronized clock. */
	enum ifl_utc_source utc_source;
};

/** Status values sent in command acknowledgements. */
enum ifl_status {
	IFL_STAT__OK = 0x00,
	IFL_STAT__UNKNOWN_CMD = 0x01,
	IFL_STAT__BAD_LEN = 0x02,
	IFL_STAT__BAD_PARAM = 0x03,
	IFL_STAT__BUSY = 0x04,
	IFL_STAT__NOT_SUPPORTED = 0x05,
	IFL_STAT__NO_MEMORY = 0x07,
	IFL_STAT__INTERNAL_ERR = 0xff,
};

/** Result of submitting a command transmission request. */
enum ifl_tx_request_status {
	IFL_TX_REQ_STATUS_SUCCESS,
	IFL_TX_REQ_STATUS_UNAVAILABLE,
	IFL_TX_REQ_STATUS_MUTEX_TIMEOUT,
	IFL_TX_REQ_STATUS_NO_RESOURCES,
	IFL_TX_REQ_STATUS_ID_GENERATION_FAILED,
	IFL_TX_REQ_STATUS_MSGQ_PUT_TIMEOUT,
	IFL_TX_REQ_STATUS_START_HANDLE_TIMEOUT,
	IFL_TX_REQ_STATUS_FINISH_HANDLE_TIMEOUT,
	IFL_TX_REQ_STATUS_INVALID_PARAM,
};

/** Result of initializing the local inter-firmware link. */
enum ifl_init_status {
	IFL_INIT_STATUS_NOT_STARTED,
	IFL_INIT_STATUS_SUCCESS,
	IFL_INIT_STATUS_UART_INIT_FAILED,
	IFL_INIT_STATUS_QUEUE_INIT_FAILED,
	IFL_INIT_STATUS_SYNC_OBJ_CREATE_FAILED,
	IFL_INIT_STATUS_TX_THREAD_FAILED,
	IFL_INIT_STATUS_RX_THREAD_FAILED,
	IFL_INIT_STATUS_FRAME_PARSER_THREAD_FAILED,
	IFL_INIT_STATUS_UART_RX_ENABLE_FAILED,
};

struct device;

/** Parameters for a command transmission. */
struct ifl_tx_params {
	uint8_t command;
	const uint8_t *payload;
	size_t payload_len;
	uint8_t max_attempts;
	bool wait_for_response;
	uint32_t response_timeout_ms;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	/** Override the ACK timeout for a verification command; zero uses the default. */
	uint32_t verification_ack_timeout_ms;
	/** Drop up to this many matching replies of the selected type. */
	uint8_t verification_drop_type;
	uint8_t verification_drop_limit;
#endif
};

/** Transmission results, including caller-owned response storage. */
struct ifl_tx_result {
	bool ack_timed_out;
	bool cmd_acked;
	bool cmd_accepted;
	bool response_timed_out;
	uint8_t response[IFL_MAX_PAYLOAD_SIZE];
	size_t response_len;
	uint64_t response_order;
#ifdef CONFIG_EASNFW_IMG_TYPE_VERIF
	/** Number of transmission attempts and deliberately dropped replies. */
	uint8_t verification_attempts;
	uint8_t verification_dropped;
#endif
};

/** Decoded frame; payload storage remains owned by the caller. */
struct ifl_frame {
	uint8_t type;
	uint8_t command;
	uint8_t request_id[IFL_REQUEST_ID_SIZE];
	uint8_t flags;
	const uint8_t *payload;
	size_t payload_len;
};

/** Firmware-information payload; version storage remains owned by the caller. */
struct ifl_fw_info {
	const uint8_t *version;
	size_t version_len;
	uint32_t reset_cause;
};

/**
 * @brief Initialize the IFL queues, threads and UART.
 *
 * @param dev Dedicated IFL UART device.
 * @return 0 on success, or a negative error code.
 */
int ifl_init(const struct device *dev);

/**
 * @brief Obtain the latest local IFL initialization status.
 *
 * @return Initialization status.
 */
enum ifl_init_status ifl_init_status_get(void);

/**
 * @brief Latch a peer request to stop local acquisition.
 *
 * @return 0 on success or -ENOTSUP when this component cannot acquire data.
 */
int ifl_stop_acquisition(void);

/**
 * @brief Submit a command and wait for its transmission results.
 *
 * @param params Transmission parameters and command payload.
 * @param result Caller-owned destination for the results.
 * @return Request status.
 */
enum ifl_tx_request_status ifl_transmit_sync(const struct ifl_tx_params *params,
					    struct ifl_tx_result *result);

/**
 * @brief Queue a command without waiting for its transmission results.
 *
 * @param params Transmission parameters and command payload.
 * @return Request status.
 */
enum ifl_tx_request_status ifl_transmit_async(const struct ifl_tx_params *params);

/**
 * @brief Encode firmware information for an IFL command or response.
 *
 * @param info Version and Zephyr reset-cause bitmask.
 * @param output Destination for the encoded payload.
 * @param capacity Available output bytes.
 * @param output_len Receives the number of bytes written on success.
 * @return 0 on success, or a negative error code.
 */
int ifl_fw_info_encode(const struct ifl_fw_info *info, uint8_t *output,
		       size_t capacity, size_t *output_len);

/**
 * @brief Decode firmware information from an IFL command or response.
 *
 * The returned version points into @p payload and is not NUL-terminated.
 *
 * @param payload Encoded firmware-information payload.
 * @param payload_len Payload length.
 * @param info Receives the decoded firmware information.
 * @return 0 on success, or a negative error code.
 */
int ifl_fw_info_decode(const uint8_t *payload, size_t payload_len,
		       struct ifl_fw_info *info);

/**
 * @brief Encode a cloud connectivity-status response.
 *
 * @param status Status to encode.
 * @param output Destination buffer.
 * @param capacity Available output bytes.
 * @return 0 on success or a negative error code.
 */
int ifl_cloud_status_encode(const struct cloud_connectivity_status *status,
			    uint8_t *output, size_t capacity);

/**
 * @brief Decode and validate a cloud connectivity-status response.
 *
 * @param payload Encoded status.
 * @param length Encoded byte count.
 * @param status Destination status.
 * @return 0 on success or a negative error code.
 */
int ifl_cloud_status_decode(const uint8_t *payload, size_t length,
			    struct cloud_connectivity_status *status);

/**
 * @brief Request EASNFW-CLOUD connectivity status over IFL.
 *
 * @param status Receives the decoded status.
 * @param result Caller-owned IFL transmission result storage.
 * @return 0 on success or a negative error code.
 */
int ifl_cloud_status_get(struct cloud_connectivity_status *status,
			 struct ifl_tx_result *result);

/**
 * @brief Encode and delimit a frame for transmission.
 *
 * @param frame Decoded frame to encode.
 * @param output Destination for the complete wire frame.
 * @param capacity Available output bytes.
 * @param output_len Receives the number of bytes written on success.
 * @return 0 on success, or a negative error code.
 */
int ifl_frame_encode(const struct ifl_frame *frame, uint8_t *output,
		     size_t capacity, size_t *output_len);

/**
 * @brief Decode and validate one frame without its delimiters.
 *
 * The returned payload points into @p decoded and remains valid only while
 * that buffer is retained and unchanged.
 *
 * @param encoded COBS-encoded bytes between delimiters.
 * @param encoded_len Number of encoded bytes.
 * @param decoded Caller-owned storage for the decoded frame.
 * @param capacity Available decoded bytes.
 * @param frame Receives the validated frame on success.
 * @return 0 on success, -EILSEQ for a CRC mismatch, or another negative
 *         error code for an invalid frame or insufficient storage.
 */
int ifl_frame_decode(const uint8_t *encoded, size_t encoded_len,
		     uint8_t *decoded, size_t capacity, struct ifl_frame *frame);

#endif