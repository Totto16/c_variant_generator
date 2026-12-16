#include "./generate.h"
#include "./case_name.h"
#include "./tagged_union.h"

#include "git_version.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <cwalk.h>
#include <tcolored_cio/fprintf.h>
#include <tstr_builder.h>

NODISCARD static tstr_view cwk_wrapper_get_ext(const tstr* value) {

	const char* ext = NULL;
	size_t len = 0;
	bool result = cwk_path_get_extension(tstr_cstr(value), &ext, &len);

	if(!result) {
		return TSTR_EMPTY_VIEW;
	}

	return (tstr_view){.data = ext, .len = len};
}

NODISCARD static tstr cwk_wrapper_make_absolute(tstr_static path) {

	if(cwk_path_is_absolute(path.ptr)) {
		return tstr_from_static_tstr(path);
	}

	char cwd_buffer[FILENAME_MAX];

	char* cwd = getcwd(cwd_buffer, sizeof(cwd_buffer) / sizeof(*cwd_buffer));

	if(cwd == NULL) {
		return tstr_null();
	}

	char buffer[FILENAME_MAX];

	const size_t buffer_size = sizeof(buffer) / sizeof(*buffer);

	const size_t path_size = cwk_path_get_absolute(cwd, path.ptr, buffer, sizeof(buffer));

	if(path_size >= buffer_size) {
		return tstr_null();
	}

	return tstr_from_view((tstr_view){.data = buffer, .len = path_size});
}

NODISCARD static int make_dir_recursive(char* dir) {
	if(dir == NULL) {
		return -1;
	}

	if(*dir == '\0') {
		return 0;
	}

	for(char* p = strchr(dir + 1, '/'); p != NULL; p = strchr(p + 1, '/')) {
		*p = '\0';

		int mkdir_result = mkdir(dir, S_IRWXU);

		if(mkdir_result == -1) {
			if(errno != EEXIST) {
				*p = '/';
				return -errno;
			}
		}

		*p = '/';
	}

	return 0;
}

NODISCARD static bool write_file_helper(tstr_static file, const tstr* value) {

	size_t dirname_length = 0;

	cwk_path_get_dirname(file.ptr, &dirname_length);

	if(dirname_length != 0) {

		tstr_view dirname = {.data = file.ptr, .len = dirname_length};

		if(dirname.len > file.len) {
			return false;
		}

		tstr dup_dir = tstr_from_view(dirname);

		int dir_result = make_dir_recursive(tstr_data(&dup_dir));

		tstr_free(&dup_dir);

		if(dir_result != 0) {
			return false;
		}
	}

	int file_descriptor = open(file.ptr, O_WRONLY | O_CREAT | O_TRUNC, S_IRWXU);

	if(file_descriptor < 0) {
		return false;
	}

	const char* data = tstr_cstr(value);
	const size_t total_size = tstr_len(value);

	size_t written_bytes = 0;
	size_t remaining_bytes = total_size;

	while(true) {

		ssize_t write_result = write(file_descriptor, data + written_bytes, remaining_bytes);

		if(write_result < 0) {

			close(file_descriptor);
			return false;
		}

		if((size_t)write_result == remaining_bytes) {
			break;
		}

		if((size_t)write_result > remaining_bytes) {

			close(file_descriptor);
			return false;
		}

		written_bytes += (size_t)write_result;
		remaining_bytes -= (size_t)write_result;
	}

	int close_result = close(file_descriptor);

	return (close_result == 0);
}

NODISCARD static CaseName* get_file_name_as_case_name(const tstr* file, tstr_static* const err) {

	const char* basename_ptr = NULL;
	size_t length = 0;

	cwk_path_get_basename(tstr_cstr(file), &basename_ptr, &length);

	if(basename_ptr == NULL || length == 0) {
		*err = TSTR_STATIC_LIT("couldn't get basename");
		return NULL;
	}

	const tstr_static basename = {.ptr = basename_ptr, .len = length};

	const tstr basename_tstr = tstr_from_static_tstr(basename);

	tstr_view ext = cwk_wrapper_get_ext(&basename_tstr);

	const tstr_static name = {.ptr = basename_ptr, .len = length - ext.len};

	const tstr name_tstr = tstr_from_static_tstr(name);

	return case_name_from_snake_case(&name_tstr, err);
}

#define TIME_MAX_BUFFER 128

static tstr get_now_as_iso_date(void) {
	struct timespec ts;
	int res = clock_gettime(CLOCK_REALTIME, &ts);

	if(res != 0) {
		return tstr_null();
	}

	struct tm tm;

	struct tm* res_tm = gmtime_r(&ts.tv_sec, &tm);
	if(res_tm == NULL) {
		return tstr_null();
	}

	char buf[TIME_MAX_BUFFER];
	size_t res2 = strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
	if(res2 == 0) {
		return tstr_null();
	}

	tstr result = tstr_from("");

	const size_t ms = ts.tv_nsec / 1000000;

	TStrResult tstr_res = tstr_fmt(&result, "%.*s.%03ldZ", (int)res2, buf, ms);

	if(tstr_res != TStrResultOk) {
		tstr_free(&result);
		return tstr_null();
	}

	return result;
}

#define ABI_VERSION "1.0.1"

#define VERSION STRINGIFY(_C_VARIANT_GENERATOR_VERSION_STRING)

// TODO: LibCInt shouldn't be used in tstr_builder.h
typedef int LibCInt;

const tstr_static g_clang_tidy_global_ignores[] = {
    TSTR_STATIC_LIT("readability-identifier-naming"),
    TSTR_STATIC_LIT("bugprone-reserved-identifier"),
    TSTR_STATIC_LIT("cert-dcl37-c"),
    TSTR_STATIC_LIT("cert-dcl51-cpp"),
    TSTR_STATIC_LIT("bugprone-macro-parentheses"),
};

#define ARRAY_SIZE(array) (sizeof(array) / sizeof(*array))

// TODO: assert that calculated size is the same as the manual size
#define G_CLANG_TIDY_GLOBAL_IGNORES_COUNT 5

STATIC_ASSERT(ARRAY_SIZE(g_clang_tidy_global_ignores) == G_CLANG_TIDY_GLOBAL_IGNORES_COUNT,
              "update manual array size");

#define NAME_FOR_COMPOUND_LITERAL_IGNORE_MACRO "__INTERNALS_IGNORE_C_COMPOUND_LITERALS_ERROR_IN_CPP"

#define VARIANT_DECLARATION_MACRO_IMPL(middle) "__INTERNAL_VARIANT_DECLARATION_" middle "_IMPL_"

#define VARIANT_DECLARATION_MACRO_END VARIANT_DECLARATION_MACRO_IMPL("END")
#define VARIANT_DECLARATION_MACRO_START VARIANT_DECLARATION_MACRO_IMPL("START")

#define ENUM_NARROW_NAME_FOR(X) "_IMPL_" X "_C_23_NARROW_ENUM_TO`"
#define ENUM_NARROW_NAME ENUM_NARROW_NAME_FOR(TSTR_FMT)

#define GENERIC_STATE_ASSERT "VARIANT_STATE_ASSERT"

#define STATE_STR_FN_PREFIX "_impl_get_state_string_for_variant_"

#define C_CONST "const"

#define GET_STATE_ASSERT_NAME_FOR(X) "VARIANT_" X "_STATE_ASSERT"
#define GET_STATE_ASSERT_NAME GET_STATE_ASSERT_NAME_FOR(TSTR_FMT)

// NOTE: for correct stringification we would need to escape " with \", but we didn't even do that
// in the original, as we only pass names without ", but we should assert that too
#define TO_CSTR_FOR(X) "\"" X "\""
#define TO_CSTR TO_CSTR_FOR(TSTR_FMT)
#define FMT_AS_CSTR(x) TSTR_FMT_ARGS(x)

#define ASSERT_CAN_BE_CSTR(str) ASSERT(!tstr_contains(str, "\""))

NODISCARD static tstr get_union_for_c_header(const TaggedUnion* tagged_union,
                                             const CaseName* const file_name) {

	if(TVEC_LENGTH(TaggedMember, tagged_union->member) < 2) {
		//   assert(taggedUnion.member.length >= 2, "at least two member are required")
		return tstr_null();
	}

	// assert(taggedUnion.enum.underlyingType !== null, "prefer having enums with underlying type")

	tstr result = tstr_from("");

#define FREE_AT_END() \
	do { \
		tstr_free(&result); \
	} while(false)

	const tstr* tagged_union_name_MACRO_NAME = case_name_get_MACRO_NAME(tagged_union->name.name);

	if(tagged_union_name_MACRO_NAME == NULL || tstr_is_null(tagged_union_name_MACRO_NAME)) {
		FREE_AT_END();
		return tstr_null();
	}

	const tstr* tagged_union_name_snake_case = case_name_get_snake_case(tagged_union->name.name);

	if(tagged_union_name_snake_case == NULL || tstr_is_null(tagged_union_name_snake_case)) {
		FREE_AT_END();
		return tstr_null();
	}

	const tstr* tagged_union_name_PascalCase = case_name_get_PascalCase(tagged_union->name.name);

	if(tagged_union_name_PascalCase == NULL || tstr_is_null(tagged_union_name_PascalCase)) {
		FREE_AT_END();
		return tstr_null();
	}

	ASSERT_CAN_BE_CSTR(tagged_union_name_PascalCase);

	TStrResult res = tstr_fmt(&result,
	                          "#define " GET_STATE_ASSERT_NAME "(state, expected_state) "
	                          "" GENERIC_STATE_ASSERT "(state, expected_state, " TSTR_FMT ", "
	                          "" TO_CSTR "\\\n"
	                          "	)\n"
	                          "\n",
	                          TSTR_FMT_ARGS(*tagged_union_name_MACRO_NAME),
	                          TSTR_FMT_ARGS(*tagged_union_name_snake_case),
	                          FMT_AS_CSTR(*tagged_union_name_PascalCase));

	if(res != TStrResultOk) {
		FREE_AT_END();
		return tstr_null();
	}

	auto i = generatePoisonPragma(poisonedNames, true);

	res = tstr_fmt(
	    &result,
	    "//TODO: maybe use different identifier names for implementations, so that this doesn't "
	    "trigger a poisoned identifier error: see \n"
	    "// https://github.com/Totto16/trc/commit/07901470b42f00e415f15d9985b524d2a5aa3b00\n"
	    "" TSTR_FMT "\n"
	    "`\n",
	    TSTR_FMT_ARGS(i));

	if(res != TStrResultOk) {
		FREE_AT_END();
		return tstr_null();
	}

	// TODO
	UNUSED(file_name);

	return result;
}

#undef FREE_AT_END

NODISCARD static tstr generate_variants_impl(StringBuilder* string_builder,
                                             const TaggedUnionArray* const taggedUnions,
                                             const CaseName* const file_name) {

	tstr iso_date = get_now_as_iso_date();

	if(tstr_is_null(&iso_date)) {
		return TSTR_LIT("Invalid ISO DATE");
	}

#define FREE_AT_END() \
	do { \
		tstr_free(&iso_date); \
	} while(false)

	STRING_BUILDER_APPENDF(string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	                       ,
	                       "#pragma once\n"
	                       "\n"
	                       "/** Generated header\n"
	                       " * with: c_variant_generator\n"
	                       " * version: " VERSION "\n"
	                       " * commit: " GIT_COMMIT_HASH "\n"
	                       " * date: " TSTR_FMT "\n"
	                       " * repo: "
	                       "https://github.com/Totto16/c_variant_generator\n"
	                       " * lang: C\n"
	                       " * ABI: v" ABI_VERSION "\n"
	                       " **/\n"
	                       "\n",
	                       TSTR_FMT_ARGS(iso_date));

	tstr_free(&iso_date);

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
	} while(false)

	{

		string_builder_append_single(string_builder, "/* NOLINTBEGIN(");

		for(size_t i = 0; i < G_CLANG_TIDY_GLOBAL_IGNORES_COUNT; ++i) {
			if(i != 0) {
				string_builder_append_single(string_builder, ",");
			}

			string_builder_append_tstr_static(string_builder, g_clang_tidy_global_ignores[i]);
		}

		string_builder_append_single(string_builder, "*/\n"
		                                             "\n");
	}

	// NOTE: generate macros are not needed for the C version
	//  ${await addGenerateMacros("variants")}
	//  would be here

	string_builder_append_single(
	    string_builder,
	    "#ifdef __cplusplus\n"
	    "\n"
	    "#if defined(__clang__)\n"
	    "	#define " NAME_FOR_COMPOUND_LITERAL_IGNORE_MACRO
	    "() _Pragma (\"GCC diagnostic ignored \\\"-Wc99-extensions\\\"\")\n"
	    "#elif defined(__GNUC__)\n"
	    "	/* I don't care, that this disables many errors, as this header should only be used "
	    "from C, if it is used fom C++, the errors don't matter */\n"
	    "	#define " NAME_FOR_COMPOUND_LITERAL_IGNORE_MACRO
	    "() _Pragma (\"GCC diagnostic ignored \\\"-Wpedantic\\\"\")\n"
	    "#else\n"
	    "	#define " NAME_FOR_COMPOUND_LITERAL_IGNORE_MACRO "()\n"
	    "#endif\n"
	    "\n"
	    "	#define " VARIANT_DECLARATION_MACRO_START
	    "() _Pragma (\"GCC diagnostic push\") " NAME_FOR_COMPOUND_LITERAL_IGNORE_MACRO "()\n"
	    "	#define " VARIANT_DECLARATION_MACRO_END "() _Pragma (\"GCC diagnostic pop\")\n"
	    "#else\n"
	    "	#define " VARIANT_DECLARATION_MACRO_START "()\n"
	    "	#define " VARIANT_DECLARATION_MACRO_END "()\n"
	    "#endif\n"
	    "\n"
	    "#include <tstr.h>\n"
	    "\n"
	    "#ifdef __cplusplus\n"
	    "extern \"C\" {\n"
	    "	" VARIANT_DECLARATION_MACRO_START "()\n"
	    "#endif\n"
	    "\n"
	    "// utils macros\n"
	    "\n"
	    "\n");

	const tstr* file_name_MACRO_NAME = case_name_get_MACRO_NAME(file_name);

	if(file_name_MACRO_NAME == NULL || tstr_is_null(file_name_MACRO_NAME)) {
		FREE_AT_END();
		return TSTR_LIT("Invalid MACRO NAME for filename");
	}

	STRING_BUILDER_APPENDF(
	    string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	    ,
	    "#if !defined(VARIANT_IMPL_" TSTR_FMT "_COMPILED_WITH_NARROWED_ENUMS)\n"
	    "	#error \"define 'VARIANT_IMPL_" TSTR_FMT
	    "_COMPILED_WITH_NARROWED_ENUMS' to make enums work in all cases\"\n"
	    "#elif VARIANT_IMPL_" TSTR_FMT "_COMPILED_WITH_NARROWED_ENUMS == 1\n"
	    "	#define " ENUM_NARROW_NAME "(x) : x\n"
	    "#elif VARIANT_IMPL_" TSTR_FMT "_COMPILED_WITH_NARROWED_ENUMS == 0\n"
	    "	#define " ENUM_NARROW_NAME "(x)\n"
	    "#else\n"
	    "	#error \"value of 'VARIANT_IMPL_" TSTR_FMT
	    "_COMPILED_WITH_NARROWED_ENUMS' can only be 0 or 1 (like a "
	    "boolean)\"\n"
	    "#endif\n"
	    "\n",
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME), TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME), TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME), TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME));

	STRING_BUILDER_APPENDF(
	    string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	    ,
	    "#if (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 202000) || __cplusplus\n"
	    "	#define " TSTR_FMT "_NODISCARD [[nodiscard]]\n"
	    "	#define " TSTR_FMT "_MAYBE_UNUSED [[maybe_unused]]\n"
	    "#else\n"
	    "	// see e.g. https://www.gnu.org/software/gnulib/manual/html_node/Attributes.html\n"
	    "	#define " TSTR_FMT "_NODISCARD __attribute__((__warn_unused_result__))\n"
	    "	#define " TSTR_FMT "_MAYBE_UNUSED __attribute__((__unused__))\n"
	    "#endif\n"
	    "\n"
	    "#define " TSTR_FMT "_UNUSED(v) ((void)(v))\n"
	    "\n",
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME), TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME), TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME));

	STRING_BUILDER_APPENDF(
	    string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	    ,
	    "// cool trick from here:\n"
	    "// "
	    "https://stackoverflow.com/questions/777261/"
	    "avoiding-unused-variables-warnings-when-using-assert-in-a-release-build\n"
	    "#ifdef NDEBUG\n"
	    "	#define " TSTR_FMT "_UNREACHABLE() \\\n"
	    "		do { \\\n"
	    "			fprintf(stderr, \"[%%s %%s:%%d]: UNREACHABLE\\n\", __func__, __FILE__, "
	    "__LINE__); \\\n"
	    "			exit(EXIT_FAILURE); \\\n"
	    "		} while(false)\\\n"
	    "#else\n"
	    "	#include <assert.h>\n"
	    "\n"
	    "	#define " TSTR_FMT "_UNREACHABLE() \\\n"
	    "		do { \\\n"
	    "			assert(false && \"UNREACHABLE\"); /* NOLINT(cert-dcl03-c,misc-static-assert) "
	    "*/ \\\n"
	    "		} while(false)\n"
	    "#endif\n"
	    "\n"
	    "// end utils macros\n"
	    "\n"
	    "#ifndef VARIANT_CASE_END\n"
	    "	#define VARIANT_CASE_END() \\\n"
	    "		" TSTR_FMT "_UNREACHABLE_WITH_MESSAGE_SINGLE(\"macro trick with for loops for "
	    "getting the value was implemented wrong\")\n"
	    "#endif\n"
	    "\n",
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME), TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME));

	STRING_BUILDER_APPENDF(
	    string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	    ,
	    "#ifndef " GENERIC_STATE_ASSERT "\n"
	    "	#define " GENERIC_STATE_ASSERT "(state, expected_state, variant_name, VariantName) \\\n"
	    "		do { \\\n"
	    "			if ((state) != (expected_state)) { \\\n"
	    "				tstr_static " C_CONST " state_str = " STATE_STR_FN_PREFIX
	    "##variant_name(state); \\\n"
	    "				tstr_static " C_CONST " expected_state_str = " STATE_STR_FN_PREFIX
	    "##variant_name(expected_state); \\\n"
	    "				" TSTR_FMT
	    "_UNREACHABLE_WITH_MESSAGE(\"Invalid variant access for variant '%%s': "
	    "state was \" TSTR_FMT \\\n"
	    "						\" but expected \" TSTR_FMT, VariantName, "
	    "TSTR_STATIC_FMT_ARGS(state_str), \\\n"
	    "					TSTR_STATIC_FMT_ARGS(expected_state_str)); \\\n"
	    "			} \\\n"
	    "		} while (false)\n"
	    "#endif\n"
	    "\n",
	    TSTR_FMT_ARGS(*file_name_MACRO_NAME));

	// global macros

	STRING_BUILDER_APPENDF(string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	                       ,
	                       "#define " TSTR_FMT "_UNREACHABLE_WITH_MESSAGE(msg, ...) do {\\\n"
	                       "	fprintf(stderr,\\\n"
	                       "		\"[%%s %%s:%%d]: UNREACHABLE: \" msg \"\\n\",\\\n"
	                       "		__func__, __FILE__, __LINE__, __VA_ARGS__\\\n"
	                       "	);\\\n"
	                       "		" TSTR_FMT "_UNREACHABLE();\\\n"
	                       "} while (false)\\\n"
	                       "\n"
	                       "\n",
	                       TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	                       TSTR_FMT_ARGS(*file_name_MACRO_NAME));

	STRING_BUILDER_APPENDF(string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
	                       ,

	                       "#define " TSTR_FMT "_UNREACHABLE_WITH_MESSAGE_SINGLE(msg) " TSTR_FMT
	                       "_UNREACHABLE_WITH_MESSAGE(msg \"%%s\", \"\")"
	                       "\n",
	                       TSTR_FMT_ARGS(*file_name_MACRO_NAME),
	                       TSTR_FMT_ARGS(*file_name_MACRO_NAME));

	// TODO
	for(size_t i = 0; i < TVEC_LENGTH(TaggedUnion, *taggedUnions); ++i) {
		const TaggedUnion* taggedUnion = TVEC_GET_AT(TaggedUnion, taggedUnions, i);

		tstr union_for_c_header = get_union_for_c_header(taggedUnion, file_name);

		if(tstr_is_null(&union_for_c_header)) {
			FREE_AT_END();
			return TSTR_LIT("Invalid tagged union");
		}

		STRING_BUILDER_APPENDF(string_builder, FREE_AT_END(); return TSTR_LIT("OOM");
		                       , TSTR_FMT "\n\n", TSTR_FMT_ARGS(union_for_c_header));

		tstr_free(&union_for_c_header);
	}

	string_builder_append_single(string_builder, "#ifdef __cplusplus\n"
	                                             "	" VARIANT_DECLARATION_MACRO_END "()\n"
	                                             "}\n"
	                                             "#endif\n"
	                                             "\n");

	// TODO: cpp features

	{

		string_builder_append_single(string_builder, "/* NOLINTEND(");

		for(size_t i = 0; i < G_CLANG_TIDY_GLOBAL_IGNORES_COUNT; ++i) {
			if(i != 0) {
				string_builder_append_single(string_builder, ",");
			}

			string_builder_append_tstr_static(string_builder, g_clang_tidy_global_ignores[i]);
		}

		string_builder_append_single(string_builder, "*/\n");
	}

	return tstr_null();
}
#undef FREE_AT_END

NODISCARD ExitCode generate_variants(tstr_static input, tstr_static output) {

	if(input.ptr == NULL || output.ptr == NULL) {
		tcolored_cio_fprintf(stderr, COLOR_RED
		                     "IMPLEMENTATION ERROR: input strings are <NULL>\n" COLOR_RESET);
		return ExitCodeFailure;
	}

#define FREE_AT_END() \
	do { \
	} while(false)

	tstr input_abs = cwk_wrapper_make_absolute(input);

	if(tstr_is_null(&input_abs)) {
		tcolored_cio_fprintf(stderr,
		                     COLOR_RED
		                     "Input file path can't be made absolute: " COLOR_YELLOW TSTR_FMT
		                     "\n" COLOR_RESET,
		                     TSTR_STATIC_FMT_ARGS(input));
		FREE_AT_END();
		return ExitCodeFailure;
	}

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
		tstr_free(&input_abs); \
	} while(false)

	tstr output_abs = cwk_wrapper_make_absolute(output);

	if(tstr_is_null(&output_abs)) {
		tcolored_cio_fprintf(stderr,
		                     COLOR_RED
		                     "Output file path can't be made absolute: " COLOR_YELLOW TSTR_FMT
		                     "\n" COLOR_RESET,
		                     TSTR_STATIC_FMT_ARGS(output));
		FREE_AT_END();
		return ExitCodeFailure;
	}

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
		tstr_free(&output_abs); \
		tstr_free(&input_abs); \
	} while(false)

	const tstr_view input_extension = cwk_wrapper_get_ext(&input_abs);

	if(!tstr_view_eq_view(input_extension, TSTR_TSV(".json"))) {
		tcolored_cio_fprintf(stderr,
		                     COLOR_RED "Input file has not a " COLOR_YELLOW ".json" COLOR_RED
		                               " extension: " COLOR_YELLOW TSTR_FMT "\n" COLOR_RESET,
		                     TSV_FMT_ARGS(input_extension));
		FREE_AT_END();
		return ExitCodeFailure;
	}

	const tstr_view output_extension = cwk_wrapper_get_ext(&output_abs);

	if(!tstr_view_eq_view(output_extension, TSTR_TSV(".h"))) {
		tcolored_cio_fprintf(stderr,
		                     COLOR_RED "Output file has not a " COLOR_YELLOW ".h" COLOR_RED
		                               " extension: " COLOR_YELLOW TSTR_FMT "\n" COLOR_RESET,
		                     TSV_FMT_ARGS(output_extension));
		FREE_AT_END();
		return ExitCodeFailure;
	}

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
		tstr_free(&output_abs); \
		tstr_free(&input_abs); \
	} while(false)

	tstr_static err = TSTR_STATIC_LIT("<Unknown error>");

	CaseName* file_name = get_file_name_as_case_name(&output_abs, &err);

	if(file_name == NULL) {
		tcolored_cio_fprintf(
		    stderr,
		    COLOR_RED "Error: Can't get the CaseName for the filename: " COLOR_YELLOW TSTR_FMT
		              "\n" COLOR_RESET,
		    TSTR_STATIC_FMT_ARGS(err));
		FREE_AT_END();
		return ExitCodeFailure;
	}

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
		free_case_name(file_name); \
		tstr_free(&output_abs); \
		tstr_free(&input_abs); \
	} while(false)

	TaggedUnionArray taggedUnions = TVEC_EMPTY(TaggedUnion);

	tstr_static err2 = get_tagged_unions(&input_abs, &taggedUnions);

	if(!tstr_static_is_null(err2)) {
		tcolored_cio_fprintf(
		    stderr,
		    COLOR_BOLD_RED "Error: " COLOR_RED
		                   "Can't get the TaggedUnions from the input file: " COLOR_YELLOW TSTR_FMT
		                   "\n" COLOR_RESET,
		    TSTR_STATIC_FMT_ARGS(err2));
		FREE_AT_END();
		return ExitCodeFailure;
	}

	StringBuilder* string_builder = string_builder_init();

	if(string_builder == NULL) {
		FREE_AT_END();
		return ExitCodeFailure;
	}

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
		free_tagged_union_array(&taggedUnions); \
		free_case_name(file_name); \
		free_string_builder(string_builder); \
		tstr_free(&output_abs); \
		tstr_free(&input_abs); \
	} while(false)

	tstr err3 = generate_variants_impl(string_builder, &taggedUnions, file_name);

	if(!tstr_is_null(&err3)) {
		tcolored_cio_fprintf(stderr,
		                     COLOR_RED "Error: implementation error: " COLOR_YELLOW TSTR_FMT
		                               "\n" COLOR_RESET,
		                     TSTR_FMT_ARGS(err3));
		FREE_AT_END();
		return ExitCodeFailure;
	}

	tstr value = string_builder_release_into_tstr(&string_builder);

	if(tstr_is_null(&value)) {
		tcolored_cio_fprintf(stderr, COLOR_RED
		                     "Error: couldn't get string from string builder\n" COLOR_RESET);
		FREE_AT_END();
		return ExitCodeFailure;
	}

#undef FREE_AT_END
#define FREE_AT_END() \
	do { \
		tstr_free(&value); \
		free_tagged_union_array(&taggedUnions); \
		free_case_name(file_name); \
		free_string_builder(string_builder); \
		tstr_free(&output_abs); \
		tstr_free(&input_abs); \
	} while(false)

	bool write_result = write_file_helper(output, &value);

	if(!write_result) {
		tcolored_cio_fprintf(stderr,
		                     COLOR_RED "Error: couldn't write to file: " COLOR_YELLOW TSTR_FMT
		                               "\n" COLOR_RESET,
		                     TSTR_STATIC_FMT_ARGS(input));
		FREE_AT_END();
		return ExitCodeFailure;
	}

	FREE_AT_END();

	return ExitCodeSuccess;
}

#undef FREE_AT_END
