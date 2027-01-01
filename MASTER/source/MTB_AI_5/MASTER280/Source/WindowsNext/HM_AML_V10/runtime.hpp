#pragma once
#include <array>
#include <string>
#include <vector>
namespace mtb::math10 {
using Values = std::vector<double>;
struct Result {
  bool ok = false;
  Values values;
  std::string error;
};
struct Lesson {
  const char *id, *title, *summary, *source;
  unsigned module;
};
const std::vector<Lesson> &lessons();
const char *usage(unsigned id);
Result run(unsigned id, const Values &args);
std::string command(const std::string &prompt);
bool blend(std::array<double, 4> &rotation, const std::array<double, 4> &target,
           double t);
bool tether(double &x, double &y, double ax, double ay, double length,
            double massInv, double compliance, double &multiplier);
bool area(const std::vector<unsigned char> &source, unsigned w, unsigned h,
          unsigned dw, unsigned dh, std::vector<unsigned char> &out);
} // namespace mtb::math10

#include <future>
namespace mtb::math10 {
enum class GridMethod { MatrixFree, SparseAuto, IC0, AMG };
struct GridResult {
  bool ok = false;
  Values values;
  std::string method, error;
  int iterations = 0;
  double relative_residual = 0;
};
// Unit-spacing, zero exterior, interior cells in x-fastest order.
GridResult grid(unsigned nx, unsigned ny, unsigned nz, const Values &rhs,
                GridMethod method = GridMethod::MatrixFree);
std::future<GridResult> submit_grid(unsigned nx, unsigned ny, unsigned nz,
                                    Values rhs,
                                    GridMethod method = GridMethod::MatrixFree);
Result diffuse(unsigned width, unsigned height, const Values &luminance,
               double strength);
Result drag(double vx, double vy, double nx, double ny, double rate);
} // namespace mtb::math10
