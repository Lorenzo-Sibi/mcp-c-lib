// Author: Lorenzo Sibi


#ifndef MESSAGE_H
#define MESSAGE_H

#define REQUEST_MESSAGE         0x01
#define RESPONSE_MESSAGE        0x02
#define RESULT_MESSAGE          0x03
#define ERROR_MESSAGE           0x04
#define NOTIFICATION_MESSAGE    0x05
#define BATCH_REQUEST_MESSAGE   0x06
#define BATCH_RESPONSE_MESSAGE  0x07


// TODO: since both Notifications and requests have a "method" field, we should define constant strings for them
#define REQ_METHOD_PING         "ping"
#define REQ_METHOD_ECHO         "echo"
#define REQ_METHOD_INITIALIZE   "initialize"

#define NOT_METHOD_CANCEL       "notifications/cancelled"
// etc... TODO

// Messages configurations
#define MAX_TIMEOUT_MS       5000
#define DEFAULT_TIMEOUT_MS 2000
#define RESET_TIMEOUT_ON_PROGRESS 1


typedef struct {
    long int id;  // At the moment only long integer IDs, but could be extended to string. NOT NULL
    char* method;
    char* params; // JSON string representing parameters. COULD be array or object. NULL if no params
} mcp_request;

typedef struct  {
    long int id;  // Must match the request ID
    char* result; // JSON string representing the result. Can be NULL
    char* _meta; 
} mcp_result_response;

typedef  struct {
    long int id; // Must match the request ID
    int error_code; // mandatory 
    char* message;  // mandatory
    char* error_data;  // CAN be NULL
} mpc_error_response;

typedef struct {
    char* method;
    char* params; // JSON string representing parameters. COULD be array or object. NULL if no params
} mcp_notification;

#endif