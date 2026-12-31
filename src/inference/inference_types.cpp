#include "axios/inference/inference_types.hpp"

namespace axios::inference {

std::string execution_status_to_string(ExecutionStatus status) {
    switch (status) {
        case ExecutionStatus::Uninitialized:
            return "uninitialized";
        case ExecutionStatus::Idle:
            return "idle";
        case ExecutionStatus::Loading:
            return "loading";
        case ExecutionStatus::Ready:
            return "ready";
        case ExecutionStatus::Generating:
            return "generating";
        case ExecutionStatus::Cancelling:
            return "cancelling";
        case ExecutionStatus::Error:
            return "error";
    }
    return "unknown";
}

}  // namespace axios::inference
