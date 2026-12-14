#pragma once

// Keep STL support. No ETL_THROW_EXCEPTIONS or ETL_NO_CHECKS.
// Expected resource exhaustion must be handled before calling push/create.
#define ETL_CHECK_PUSH_POP
#define ETL_USE_ASSERT_FUNCTION
