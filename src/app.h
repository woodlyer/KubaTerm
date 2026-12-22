#pragma once
#include "common.h"

class App {
public:
    App();
    ~App();
    int run(HINSTANCE hInst, int nCmdShow);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
