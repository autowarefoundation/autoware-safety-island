// Copyright (c) 2026, Open AD Kit contributors.
// SPDX-License-Identifier: Apache-2.0
//
// Stands in for include/common/dds/dds.hpp in the controller tests. Node, Timer,
// Clock and the whole Controller are the real sources; only the DDS entities are
// replaced: samples come from, and go to, controller_harness.cpp.

#ifndef COMMON__DDS_HPP_
#define COMMON__DDS_HPP_

#include <dds/dds.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/logger/logger.hpp"
using namespace common::logger;

template<typename T>
using callback_subscriber = void (*)(const T * msg, void * arg);

namespace harness
{
void nextStep();  // ends a step of the simulation and fills the inbox for the next one
void published(const std::string & topic, const void * sample);
inline std::map<std::string, std::shared_ptr<void>> inbox;  // KEEP_LAST 1, as the real readers
}  // namespace harness

template<typename MessageT>
class Publisher
{
public:
  explicit Publisher(std::string topic) : topic_(std::move(topic)) {}
  bool publish(const MessageT & m) {harness::published(topic_, &m); return true;}

private:
  std::string topic_;
};

class DDS
{
public:
  explicit DDS(const std::string &) {}

  template<typename MessageT>
  std::shared_ptr<Publisher<MessageT>> create_publisher_dds(
    const std::string & topic, const dds_topic_descriptor_t *)
  {
    return std::make_shared<Publisher<MessageT>>(topic);
  }

  template<typename T>
  std::shared_ptr<int> create_subscription_dds(
    const std::string & topic, const dds_topic_descriptor_t *, callback_subscriber<T> callback,
    void * arg, dds_durability_kind_t = DDS_DURABILITY_VOLATILE)
  {
    subscriptions_.push_back([ = ]() {
        const auto it = harness::inbox.find(topic);
        if (it == harness::inbox.end()) {return;}
        const auto sample = it->second;
        harness::inbox.erase(it);
        const T msg = *static_cast<const T *>(sample.get());
        callback(&msg, arg);
      });
    return std::make_shared<int>(0);
  }

  void execute_subscriptions()
  {
    harness::nextStep();
    for (auto & s : subscriptions_) {s();}
  }
  bool has_subscriptions() {return !subscriptions_.empty();}

private:
  std::vector<std::function<void()>> subscriptions_;
};

#endif  // COMMON__DDS_HPP_
