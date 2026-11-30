/* SPDX-License-Identifier: GPL-2.0-or-later */
/* EN: Maps Swift tags to the editor's symbol types and sidebar groups.
 * RU: Сопоставляет теги Swift с типами символов и группами боковой панели. */

static TMParserMapEntry map_SWIFT[] = {
	{'c', tm_tag_class_t},
	{'s', tm_tag_struct_t},
	{'g', tm_tag_enum_t},
	{'i', tm_tag_interface_t},
	{'f', tm_tag_function_t},
	{'m', tm_tag_method_t},
	{'v', tm_tag_variable_t},
	{'p', tm_tag_field_t},
	{'e', tm_tag_enumerator_t},
	{'t', tm_tag_typedef_t},
	{'M', tm_tag_macro_t},
};

static TMParserMapGroup group_SWIFT[] = {
	{N_("Interfaces"), TM_ICON_STRUCT, tm_tag_interface_t},
	{N_("Classes"), TM_ICON_CLASS, tm_tag_class_t},
	{N_("Structs"), TM_ICON_STRUCT, tm_tag_struct_t},
	{N_("Enums"), TM_ICON_STRUCT, tm_tag_enum_t | tm_tag_enumerator_t},
	{N_("Functions"), TM_ICON_METHOD, tm_tag_function_t | tm_tag_method_t},
	{N_("Members"), TM_ICON_MEMBER, tm_tag_field_t},
	{N_("Variables"), TM_ICON_VAR, tm_tag_variable_t},
	{N_("Typedefs / Enums"), TM_ICON_STRUCT, tm_tag_typedef_t},
	{N_("Macros"), TM_ICON_MACRO, tm_tag_macro_t},
};
