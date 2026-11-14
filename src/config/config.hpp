// src/config/config.hpp
#pragma once

#include <string>
#include <vector>

class Config {
public:
    bool save(const std::string& name) const;
    bool load(const std::string& name);
    void reset_defaults();

    std::vector<std::string> list() const;
    static std::string directory();

private:
    static std::string path_for(const std::string& name);
    static bool        name_ok(const std::string& name);
};

inline Config g_config;
