#include "camera/libcamera_source.hpp"

#include <libcamera/libcamera.h>
#include <sys/mman.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace rover::camera {
namespace lc = libcamera;

namespace {

struct Mapping {
    void* address;
    std::size_t length;
};

// Where each plane of a buffer is in memory, once mapped.
struct MappedBuffer {
    std::vector<const std::uint8_t*> planes;
};

}  // namespace

struct LibcameraSource::Impl {
    double lens_position;
    lc::CameraManager manager;
    std::shared_ptr<lc::Camera> camera;
    std::unique_ptr<lc::CameraConfiguration> config;
    std::unique_ptr<lc::FrameBufferAllocator> allocator;
    lc::Stream* large = nullptr;
    lc::Stream* small = nullptr;
    std::vector<std::unique_ptr<lc::Request>> requests;
    std::vector<Mapping> mappings;
    std::map<const lc::FrameBuffer*, MappedBuffer> mapped;

    std::mutex mutex;
    std::condition_variable completed_changed;
    std::deque<lc::Request*> completed;

    lc::Request* current = nullptr;
    lc::ControlList pending_controls;
    std::uint32_t next_seq = 0;
    std::optional<video::Exposure> locked;
    bool started = false;

    explicit Impl(double lens) : lens_position(lens) {}

    void map(const lc::FrameBuffer& buffer) {
        std::map<int, std::size_t> sizes;  // planes often share one dmabuf
        for (const auto& plane : buffer.planes()) {
            auto& size = sizes[plane.fd.get()];
            size = std::max<std::size_t>(size, plane.offset + plane.length);
        }
        std::map<int, const std::uint8_t*> bases;
        for (const auto& [fd, size] : sizes) {
            void* address = ::mmap(nullptr, size, PROT_READ, MAP_SHARED, fd, 0);
            if (address == MAP_FAILED) throw std::runtime_error("Can't map a camera buffer");
            mappings.push_back({address, size});
            bases[fd] = static_cast<const std::uint8_t*>(address);
        }
        MappedBuffer result;
        for (const auto& plane : buffer.planes()) result.planes.push_back(bases[plane.fd.get()] + plane.offset);
        mapped[&buffer] = result;
    }

    video::Yuv420View view(lc::Stream* stream, const lc::FrameBuffer* buffer) const {
        const auto& stream_config = stream->configuration();
        const int width = static_cast<int>(stream_config.size.width);
        const int height = static_cast<int>(stream_config.size.height);
        const int stride = static_cast<int>(stream_config.stride);
        const auto& planes = mapped.at(buffer).planes;
        video::Yuv420View result{width, height, planes[0], nullptr, nullptr, stride, stride / 2};
        if (planes.size() >= 3) {
            result.u = planes[1];
            result.v = planes[2];
        } else {  // one plane holding Y, then U, then V
            result.u = planes[0] + static_cast<std::ptrdiff_t>(stride) * height;
            result.v = result.u + static_cast<std::ptrdiff_t>(stride / 2) * (height / 2);
        }
        return result;
    }

    void on_completed(lc::Request* request) {
        if (request->status() == lc::Request::RequestCancelled) return;
        {
            std::lock_guard lock(mutex);
            completed.push_back(request);
        }
        completed_changed.notify_one();
    }
};

LibcameraSource::LibcameraSource(double lens_position) : impl_(std::make_unique<Impl>(lens_position)) {
    auto& d = *impl_;
    if (d.manager.start() != 0) throw std::runtime_error("Can't start libcamera");
    if (d.manager.cameras().empty()) throw std::runtime_error("No camera found");
    d.camera = d.manager.cameras().front();
    if (d.camera->acquire() != 0) throw std::runtime_error("The camera is in use by another program");

    d.config = d.camera->generateConfiguration({lc::StreamRole::VideoRecording, lc::StreamRole::Viewfinder});
    if (!d.config || d.config->size() != 2) throw std::runtime_error("The camera can't give two streams");
    d.config->at(0).size = {kLargeWidth, kLargeHeight};
    d.config->at(0).pixelFormat = lc::formats::YUV420;
    d.config->at(1).size = {kSmallWidth, kSmallHeight};
    d.config->at(1).pixelFormat = lc::formats::YUV420;
    const auto validation = d.config->validate();
    if (validation == lc::CameraConfiguration::Invalid) throw std::runtime_error("Camera setup refused");
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& stream = d.config->at(static_cast<unsigned>(i));
        if (stream.pixelFormat != lc::formats::YUV420)
            throw std::runtime_error("The camera won't give YUV420 for " + stream.toString());
    }
    if (d.camera->configure(d.config.get()) != 0) throw std::runtime_error("Can't configure the camera");
    d.large = d.config->at(0).stream();
    d.small = d.config->at(1).stream();

    d.allocator = std::make_unique<lc::FrameBufferAllocator>(d.camera);
    for (auto* stream : {d.large, d.small}) {
        if (d.allocator->allocate(stream) < 0) throw std::runtime_error("Can't allocate camera buffers");
        for (const auto& buffer : d.allocator->buffers(stream)) d.map(*buffer);
    }
    const auto& large_buffers = d.allocator->buffers(d.large);
    const auto& small_buffers = d.allocator->buffers(d.small);
    const std::size_t count = std::min(large_buffers.size(), small_buffers.size());
    for (std::size_t i = 0; i < count; ++i) {
        auto request = d.camera->createRequest();
        if (!request || request->addBuffer(d.large, large_buffers[i].get()) != 0 ||
            request->addBuffer(d.small, small_buffers[i].get()) != 0) {
            throw std::runtime_error("Can't create camera requests");
        }
        d.requests.push_back(std::move(request));
    }

    d.camera->requestCompleted.connect(&d, &Impl::on_completed);

    lc::ControlList start_controls;
    const std::int64_t frame_us = 33333;
    start_controls.set(lc::controls::FrameDurationLimits, lc::Span<const std::int64_t, 2>({frame_us, frame_us}));
    start_controls.set(lc::controls::AfMode, lc::controls::AfModeManual);
    start_controls.set(lc::controls::LensPosition, static_cast<float>(lens_position));
    if (d.camera->start(&start_controls) != 0) throw std::runtime_error("Can't start the camera");
    d.started = true;
    for (auto& request : d.requests) {
        if (d.camera->queueRequest(request.get()) != 0) throw std::runtime_error("The camera refused a request");
    }
}

LibcameraSource::~LibcameraSource() {
    auto& d = *impl_;
    if (d.started) d.camera->stop();
    if (d.camera) {
        d.camera->requestCompleted.disconnect(&d);
        d.requests.clear();
        d.allocator.reset();
        d.camera->release();
    }
    for (const auto& mapping : d.mappings) ::munmap(mapping.address, mapping.length);
    d.camera.reset();
    d.manager.stop();
}

std::optional<CapturedFrame> LibcameraSource::next(std::chrono::milliseconds max_wait) {
    auto& d = *impl_;
    if (d.current != nullptr) release();
    {
        std::unique_lock lock(d.mutex);
        if (!d.completed_changed.wait_for(lock, max_wait, [&] { return !d.completed.empty(); }))
            return std::nullopt;
        d.current = d.completed.front();
        d.completed.pop_front();
    }

    const auto& metadata = d.current->metadata();
    CapturedFrame frame;
    frame.seq = d.next_seq++;
    frame.sensor_ns = static_cast<std::uint64_t>(metadata.get(lc::controls::SensorTimestamp).value_or(0));
    frame.large = d.view(d.large, d.current->findBuffer(d.large));
    frame.small = d.view(d.small, d.current->findBuffer(d.small));
    frame.metadata.exposure_us = metadata.get(lc::controls::ExposureTime).value_or(0);
    frame.metadata.gain = metadata.get(lc::controls::AnalogueGain).value_or(1.0f);
    if (const auto gains = metadata.get(lc::controls::ColourGains)) {
        frame.metadata.red_gain = (*gains)[0];
        frame.metadata.blue_gain = (*gains)[1];
    }
    return frame;
}

void LibcameraSource::release() {
    auto& d = *impl_;
    if (d.current == nullptr) return;
    d.current->reuse(lc::Request::ReuseBuffers);
    if (!d.pending_controls.empty()) {
        d.current->controls().merge(d.pending_controls);
        d.pending_controls.clear();
    }
    const int queued = d.camera->queueRequest(d.current);
    d.current = nullptr;
    if (queued != 0) throw std::runtime_error("The camera refused a request (" + std::to_string(queued) + ")");
}

void LibcameraSource::set_exposure(const video::Exposure& exposure) {
    auto& d = *impl_;
    d.locked = exposure;
    auto& c = d.pending_controls;
    c.set(lc::controls::ExposureTimeMode, lc::controls::ExposureTimeModeManual);
    c.set(lc::controls::ExposureTime, exposure.exposure_us);
    c.set(lc::controls::AnalogueGainMode, lc::controls::AnalogueGainModeManual);
    c.set(lc::controls::AnalogueGain, static_cast<float>(exposure.gain));
    c.set(lc::controls::AwbEnable, false);
    c.set(lc::controls::ColourGains, lc::Span<const float, 2>({static_cast<float>(exposure.red_gain),
                                                               static_cast<float>(exposure.blue_gain)}));
}

void LibcameraSource::set_auto_exposure() {
    auto& d = *impl_;
    d.locked.reset();
    auto& c = d.pending_controls;
    c.clear();
    c.set(lc::controls::ExposureTimeMode, lc::controls::ExposureTimeModeAuto);
    c.set(lc::controls::AnalogueGainMode, lc::controls::AnalogueGainModeAuto);
    c.set(lc::controls::AwbEnable, true);
}

std::string LibcameraSource::describe() const {
    const auto& d = *impl_;
    const auto model = d.camera->properties().get(lc::properties::Model).value_or("unknown");
    std::ostringstream json;
    const auto stream_json = [&](lc::Stream* stream) {
        const auto& c = stream->configuration();
        json << "{\"width\":" << c.size.width << ",\"height\":" << c.size.height << ",\"stride\":" << c.stride
             << ",\"format\":\"" << c.pixelFormat.toString() << "\"}";
    };
    json << "{\"sensor\":\"" << model << "\",\"frame_us\":33333,\"lens_position_dioptres\":" << d.lens_position
         << ",\"large\":";
    stream_json(d.large);
    json << ",\"small\":";
    stream_json(d.small);
    json << ",\"large_every\":3,\"exposure\":";
    if (d.locked) {
        json << "{\"locked\":true,\"exposure_us\":" << d.locked->exposure_us << ",\"gain\":" << d.locked->gain
             << ",\"red_gain\":" << d.locked->red_gain << ",\"blue_gain\":" << d.locked->blue_gain << "}";
    } else {
        json << "{\"locked\":false}";
    }
    json << ",\"timestamps\":\"libcamera SensorTimestamp, CLOCK_MONOTONIC ns\"}\n";
    return json.str();
}

}  // namespace rover::camera
