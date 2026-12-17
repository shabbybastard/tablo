#pragma once

#include <cstddef>

namespace tablo {

/**
 * Tracks the size contract of a multipart firmware upload.
 *
 * The HTTP request Content-Length covers the whole multipart body (boundaries,
 * part headers and the CSRF form field), while WebServer's HTTPUpload only
 * counts bytes of the file part. The request length is therefore used only as
 * an upper-bound sanity check; the authoritative file size is HTTPUpload's
 * totalSize, checked against the bytes delivered to the handler.
 */
class UploadTracker {
 public:
  static constexpr size_t kMultipartOverheadBytes = 16384;

  void reset() {
    started_ = false;
    complete_ = false;
    received_bytes_ = 0;
    expected_bytes_ = 0;
  }

  bool begin(size_t request_content_length, size_t max_file_bytes) {
    reset();
    if (request_content_length == 0) return false;
    if (request_content_length > max_file_bytes &&
        request_content_length - max_file_bytes >
            kMultipartOverheadBytes) {
      return false;
    }
    started_ = true;
    return true;
  }

  bool add_chunk(size_t size, size_t max_file_bytes) {
    if (!started_ || complete_) return false;
    if (size > max_file_bytes || received_bytes_ > max_file_bytes - size) {
      return false;
    }
    received_bytes_ += size;
    return true;
  }

  bool finish(size_t total_size, size_t max_file_bytes) {
    if (!started_ || complete_) return false;
    if (total_size == 0 || total_size > max_file_bytes ||
        received_bytes_ != total_size) {
      return false;
    }
    expected_bytes_ = total_size;
    complete_ = true;
    return true;
  }

  bool started() const { return started_; }
  bool complete() const { return complete_; }
  size_t received_bytes() const { return received_bytes_; }
  size_t expected_bytes() const { return expected_bytes_; }
  bool ready() const {
    return started_ && complete_ && expected_bytes_ > 0 &&
           received_bytes_ == expected_bytes_;
  }

 private:
  bool started_ = false;
  bool complete_ = false;
  size_t received_bytes_ = 0;
  size_t expected_bytes_ = 0;
};

}  // namespace tablo
