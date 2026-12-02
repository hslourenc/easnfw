
/**
 * @brief EASNFW-SENSOR NVS entries' IDs.
 */
enum easnfwsensor_nvs_entries {
    /**
     * Stores the reason why EASNFW-SENSOR last decided to reset.
     *
     * When EASNFW-SENSOR deliberately decides to reset itself, EASNFW-SENSOR
     * updates this NVS entry with the reason for the reset (SENSOR-REQ-xyz).
     * EASNFW-SENSOR reads and then clears this NVS entry during initializatio
     * (SENSOR-REQ-002). If this NVS entry is clear at the time EASNFW-SENSOR
     * reads it, it means that the last reset was not triggered by
     * EASNFW-SENSOR's application logic (unexpected reset), and was likely due
     * to a hard fault.
     */
    EASNFWSENSOR__NVS_ENTRY__RESET_REAS = 0
};

/**
 * @brief Stores NVS initialization results.
 */
struct nvs_init_results {
    /** Result of NVS initialization. */
    int init_stat;

    /**
     * Result of NVS read test, only valid if @ref init_stat indicates success.
     */
    int rd_stat;

    /**
     * Result of NVS write test, only valid if @ref init_stat indicates
     * success.
     */
    int wr_stat;

    /**
     * Value read from , only valid if @ref init_stat and @ref rd_stat
     * indicate success.
     */
    int reset_reas;
};