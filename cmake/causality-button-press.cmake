# Apply pointer-driven :active styles to ordinary buttons in the pinned Causality build.
# Replace source with a build-directory copy named output using the remaining search/replacement pairs.
function(zist_patch_causality_source source output)
    set(original "${PROJECT_SOURCE_DIR}/vendors/causality/causality/${source}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
    file(READ "${original}" code)
    string(REPLACE "\r\n" "\n" code "${code}")
    math(EXPR last "${ARGC} - 1")
    foreach(index RANGE 2 ${last} 2)
        math(EXPR replacement "${index} + 1")
        set(before "${ARGV${index}}")
        string(FIND "${code}" "${before}" match)
        if(match EQUAL -1)
            message(FATAL_ERROR "The pinned Causality source ${source} changed. Review the button press patch.")
        endif()
        string(REPLACE "${before}" "${ARGV${replacement}}" code "${code}")
    endforeach()
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${output}" CONTENT "${code}" @ONLY)
    get_target_property(sources causality SOURCES)
    list(FIND sources "${original}" source_index)
    if(source_index EQUAL -1)
        message(FATAL_ERROR "Missing pinned Causality source ${source}. Review the button press patch.")
    endif()
    list(REMOVE_AT sources ${source_index})
    set_property(TARGET causality PROPERTY SOURCES "${sources}")
    target_sources(causality PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${output}")
endfunction()

zist_patch_causality_source(src/ui/style.c causality_button_style.c
    [=[    /* CSS spec: :active matches the activated element and its ancestors.
       Approximated here as the drag-target chain. */
    if (!n || !n->window) return false;
    Ca_Node *d = n->window->drag_node;]=]
    [=[    if (!n || !n->window) return false;
    if (n->widget_type == CA_WIDGET_BUTTON && n->widget && n->window->mouse_buttons[0] &&
        !n->desc.disabled && ((Ca_Button *)n->widget)->last_click_valid)
        return true;
    Ca_Node *d = n->window->drag_node;]=])

zist_patch_causality_source(src/ui/widget.c causality_button_widget.c
    [=[    if (!left_down) win->mouse_buttons[0] = false;
    const int16_t top_z =]=]
    [=[    /* The handled click identifies the pressed button until the pointer is released. */
    bool released = win->mouse_released[0] || (!left_down && win->mouse_buttons[0]);
    if (!left_down) win->mouse_buttons[0] = false;
    if (released || win->mouse_click_this_frame) {
        for (uint32_t i = 0; i < ca_pool_slot_count(&win->button_pool); ++i) {
            Ca_Button *button = CA_POOL_AT(win->button_pool, Ca_Button, i);
            if (!button->in_use || !button->node || !button->last_click_valid) continue;
            button->last_click_valid = false;
            ca_widget_reapply_css(button->node);
        }
    }
    const int16_t top_z =]=]
    [=[                    fbtn->last_click_valid = false;]=]
    [=[                    if (fbtn->last_click_valid) {
                        fbtn->last_click_valid = false;
                        ca_widget_reapply_css(fbtn->node);
                    }]=]
    [=[                best_btn->last_click_valid = true;
                best_btn->on_click(best_btn, best_btn->click_data);]=]
    [=[                best_btn->last_click_valid = true;
                if (left_down) ca_widget_reapply_css(best_btn->node);
                best_btn->on_click(best_btn, best_btn->click_data);]=])
