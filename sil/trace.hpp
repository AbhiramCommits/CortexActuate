/* CAN trace files: timestamp_us,id,dlc,payload_hex */
#pragma once

#include <fstream>
#include <node_app.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

inline hal::CanFrame parse_trace_line(const std::string &line) {
  std::stringstream ss(line);
  std::string time, id, dlc, hex;
  std::getline(ss, time, ',');
  std::getline(ss, id, ',');
  std::getline(ss, dlc, ',');
  std::getline(ss, hex);
  while (!hex.empty() && (hex.back() == '\r' || hex.back() == ' '))
    hex.pop_back();
  std::vector<uint8_t> bytes;
  for (size_t i = 0; i + 1 < hex.size(); i += 2)
    bytes.push_back(
        static_cast<uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
  if (bytes.size() != std::stoul(dlc) || bytes.size() > 8)
    throw std::runtime_error("payload does not match its length: " + line);
  return make_frame(static_cast<uint32_t>(std::stoul(id, nullptr, 16)), bytes,
                    std::stoull(time));
}

inline std::vector<hal::CanFrame> load_trace(const std::string &filename) {
  std::ifstream file(filename);
  std::vector<hal::CanFrame> frames;
  std::string line;
  std::getline(file, line); // header
  while (std::getline(file, line)) {
    if (!line.empty())
      frames.push_back(parse_trace_line(line));
  }
  return frames;
}
