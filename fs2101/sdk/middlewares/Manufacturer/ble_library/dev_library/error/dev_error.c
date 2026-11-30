/**
 * @file dev_error.c
  *
  */

/** @addtogroup 
 * @{
 */

 /* Includes ------------------------------------------------------------------*/
#include "dev_error.h"
/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private constants ---------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
/* Private functions ---------------------------------------------------------*/

/**
 * @brief Save the error state.
 * @param[in] error information
 * @return none
 */
static void error_save_and_stop(uint32_t info)
{
    /* static error variables - in order to prevent removal by optimizers */
    static volatile struct
    {
        uint32_t      err_code;
        uint32_t        line_num;
        const uint8_t * p_file_name;
    } m_error_data = {0,0,NULL};

    // The following variable helps Keil keep the call stack visible, in addition, it can be set to
    // 0 in the debugger to continue executing code after the error check.
    volatile bool loop = true;

        m_error_data.err_code     = ((error_info_t *)(info))->err_code;
        m_error_data.line_num     = (unsigned int) ((error_info_t *)(info))->line_num;
        m_error_data.p_file_name  = ((error_info_t *)(info))->p_file_name;

        
        
    while (loop);

}

/**
 * @brief Handle the error state.
 * @param[in] error_code error code.
 * @param[in] line_num error file line number.
 * @param[in] p_file_name error file name.
 * @return none
 */
void error_handler(uint32_t error_code, uint32_t line_num, const uint8_t * p_file_name)
{
    error_info_t error_info =
    {
        .line_num    = line_num,
        .p_file_name = p_file_name,
        .err_code    = error_code,
    };
    error_save_and_stop((uint32_t)(&error_info));
}
