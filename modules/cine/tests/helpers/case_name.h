// Names each case of a list (TEST_P) by the "name" in it.
#ifndef CINE_CASE_NAME_H
#define CINE_CASE_NAME_H
#include <gtest/gtest.h>
#include <string>

struct CaseName {
    template <class T>
    std::string operator()(const testing::TestParamInfo<T> &info) const { return info.param.name; }
};

#endif