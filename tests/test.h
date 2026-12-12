#pragma once
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
using Test = std::pair<std::string, std::function<void()>>;
std::vector<Test>& registry();
struct Register { Register(std::string name, std::function<void()> test) { registry().emplace_back(name, test); } };
#define TEST(name) static void name(); static Register register_##name(#name, name); static void name()
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + " " #expr); } while (false)
