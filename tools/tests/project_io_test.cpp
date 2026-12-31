// project_io_test — the .ptp writer's text, and the project id a trace begins with.
#include "common.h"

int main() {
    // Runs of plain bytes around every kind of byte that is not one.
    songcore::JsonWriter w(songcore::JsonLayout::Minified);
    w.begin_object();
    w.field_string("s", "ab\"c\\d\b\t\n\f\r\x01\x7F \xC3\xA9 \xFF" "end\xC3");
    w.field_int("n", -9223372036854775807LL - 1);
    w.end_object();
    CHECK(w.out == "{\"s\":\"ab\\\"c\\\\d\\b\\t\\n\\f\\r\\u0001\x7F \xC3\xA9 \xEF\xBF\xBD" "end\xEF\xBF\xBD\","
                   "\"n\":-9223372036854775808}");

    // The trace header names the pushed file by its SHA-1.
    Rig rig;
    const std::string blob = songcore::serialize_project(songcore::make_default_project());
    CHECK(rig.host.push_project(blob));
    const char* path = "project_io_test.trace";
    rig.host.set_trace(true, path);
    rig.host.play_song(0);
    rig.host.stop();
    rig.host.set_trace(false, "");
    CHECK(read_file(path).find(" project=" + songcore::sha1_hex(blob) + "\n") != std::string::npos);
    std::remove(path);

    std::puts("ok: project_io");
    return 0;
}
