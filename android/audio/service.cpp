// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "UWS6152_Audio"

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "core-impl/AudioPolicyConfigXmlConverter.h"
#include "core-impl/ChildInterface.h"
#include "core-impl/Config.h"
#include "core-impl/Module.h"
#include "core-impl/StreamAlsa.h"

namespace aidl::android::hardware::audio::core {
using common::SinkMetadata;
using common::SourceMetadata;
using ::aidl::android::media::audio::common::AudioOffloadInfo;
using ::aidl::android::media::audio::common::MicrophoneInfo;

// The kernel machine driver owns the codec/DSP route. Userspace uses ALSA
// card 0, PCM 0 in each direction, with the format negotiated by the framework.
class WatchPcm : public StreamAlsa {
  public:
    WatchPcm(StreamContext* context, const Metadata& metadata)
        : StreamAlsa(context, metadata, 3) {
        context->startStreamDataProcessor();
    }

  protected:
    std::vector<alsa::DeviceProfile> getDeviceProfiles() override {
        return {{.card = 0, .device = 0,
                 .direction = mIsInput ? PCM_IN : PCM_OUT, .isExternal = false}};
    }
};

class WatchInput final : public StreamIn, public WatchPcm {
  public:
    WatchInput(StreamContext&& context, const SinkMetadata& metadata,
               const std::vector<MicrophoneInfo>& microphones)
        : StreamIn(std::move(context), microphones), WatchPcm(&mContextInstance, metadata) {}

  private:
    void onClose(StreamDescriptor::State) override { defaultOnClose(); }
};

class WatchOutput final : public StreamOut, public WatchPcm {
  public:
    WatchOutput(StreamContext&& context, const SourceMetadata& metadata,
                const std::optional<AudioOffloadInfo>& offload)
        : StreamOut(std::move(context), offload), WatchPcm(&mContextInstance, metadata) {}

  private:
    void onClose(StreamDescriptor::State) override { defaultOnClose(); }
};

class WatchModule final : public Module {
  public:
    explicit WatchModule(std::unique_ptr<Configuration>&& config)
        : Module(Type::DEFAULT, std::move(config)) {}

  private:
    ndk::ScopedAStatus createInputStream(
            StreamContext&& context, const SinkMetadata& metadata,
            const std::vector<MicrophoneInfo>& microphones,
            std::shared_ptr<StreamIn>* result) override {
        return createStreamInstance<WatchInput>(result, std::move(context), metadata, microphones);
    }

    ndk::ScopedAStatus createOutputStream(
            StreamContext&& context, const SourceMetadata& metadata,
            const std::optional<AudioOffloadInfo>& offload,
            std::shared_ptr<StreamOut>* result) override {
        return createStreamInstance<WatchOutput>(result, std::move(context), metadata, offload);
    }
};
}  // namespace aidl::android::hardware::audio::core

int main() {
    namespace audio = aidl::android::hardware::audio::core;
    ABinderProcess_setThreadPoolMaxThreadCount(16);
    ABinderProcess_startThreadPool();

    audio::internal::AudioPolicyConfigXmlConverter converter{
            ::android::audio_get_audio_policy_config_file()};
    auto config = ndk::SharedRefBase::make<audio::Config>(converter);
    const std::string configName = std::string(audio::Config::descriptor) + "/default";
    CHECK_EQ(AServiceManager_addService(config->asBinder().get(), configName.c_str()), STATUS_OK);

    std::vector<audio::ChildInterface<audio::Module>> modules;
    auto configs = converter.releaseModuleConfigs();
    for (auto& [name, moduleConfig] : *configs) {
        const auto type = audio::Module::typeFromString(name);
        if (!type) {
            LOG(ERROR) << "Unknown module in audio policy: " << name;
            continue;
        }
        std::shared_ptr<audio::Module> module;
        if (*type == audio::Module::Type::DEFAULT) {
            module = ndk::SharedRefBase::make<audio::WatchModule>(std::move(moduleConfig));
        } else {
            module = audio::Module::createInstance(*type, std::move(moduleConfig));
        }
        if (!module) continue;
        audio::ChildInterface<audio::Module> child;
        child = std::move(module);
        const std::string instance = std::string(audio::Module::descriptor) + "/" + name;
        CHECK_EQ(AServiceManager_addService(child.getBinder(), instance.c_str()), STATUS_OK);
        modules.push_back(std::move(child));
    }
    LOG(INFO) << "UWS6152 AIDL audio registered " << modules.size() << " modules";
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
