"""Inside the Flatpak: which of the functions JUCE needs are missing in this WebKit, and does a bare GTK 3 web view start?"""
import ctypes, os, sys
NEED = {"libwebkit2gtk-4.1.so.0": """webkit_settings_new webkit_settings_set_hardware_acceleration_policy webkit_settings_set_user_agent webkit_web_view_new_with_settings
webkit_policy_decision_use webkit_policy_decision_ignore webkit_web_view_go_back webkit_web_view_go_forward webkit_web_view_reload webkit_web_view_stop_loading webkit_uri_request_get_uri
webkit_web_view_load_request webkit_uri_request_new webkit_uri_request_get_http_headers webkit_navigation_action_get_request webkit_navigation_policy_decision_get_frame_name
webkit_navigation_policy_decision_get_navigation_action webkit_web_view_get_uri webkit_web_view_run_javascript webkit_javascript_result_unref webkit_web_view_get_user_content_manager
webkit_settings_set_javascript_can_access_clipboard webkit_settings_set_enable_write_console_messages_to_stdout webkit_settings_set_enable_developer_extras
webkit_user_content_manager_register_script_message_handler webkit_user_script_new webkit_user_content_manager_add_script webkit_javascript_result_get_js_value jsc_value_to_string
webkit_web_view_run_javascript_finish webkit_web_context_register_uri_scheme webkit_web_view_get_context webkit_uri_scheme_request_get_path webkit_uri_scheme_response_new
webkit_uri_scheme_response_set_http_headers webkit_uri_scheme_response_set_status webkit_uri_scheme_request_finish_with_response""",
"libgtk-3.so.0": "gtk_init gtk_plug_new gtk_scrolled_window_new gtk_container_add gtk_widget_show_all gtk_plug_get_id gtk_main gtk_main_quit g_unix_fd_add g_object_ref g_object_unref g_bytes_new g_bytes_unref g_signal_connect_data gdk_set_allowed_backends g_memory_input_stream_new g_memory_input_stream_new_from_bytes",
"libjavascriptcoregtk-4.1.so.0": "jsc_value_to_json", "libsoup-3.0.so.0": "soup_message_headers_new soup_message_headers_append", "libglib-2.0.so.0": "g_free"}
for lib, names in NEED.items():
    try:
        h = ctypes.CDLL(lib)
    except OSError as e:
        print("cannot load", e); continue
    for n in names.split():
        if not hasattr(h, n):
            print("missing", lib, n)
g = ctypes.CDLL("libgtk-3.so.0"); g.gdk_set_allowed_backends(b"x11"); print("gtk_init_check", g.gtk_init_check(None, None), os.environ.get("DISPLAY"), os.listdir("/tmp/.X11-unix") if os.path.isdir("/tmp/.X11-unix") else "no X11 folder")
