# SPDX-License-Identifier: GPL-2.0-or-later

option(PLUGIN_STANDARD_ALIS "Install the ALiS standard plugin" OFF)
option(ALIS_BUILD_TESTS "Build ALiS non-GUI logic tests" OFF)

if(PLUGIN_STANDARD_ALIS)
	project(ALIS_PLUGIN)

	if(MSVC)
		# Official CC 2.13 bundles the VS 2017 runtime. New MSVC headers can
		# otherwise constexpr-initialize mutexes in a layout that runtime cannot
		# consume (access violation in _Cnd_wait during std::async). Initialize
		# through the runtime ABI instead, for every ALiS target in this directory.
		add_compile_definitions(_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR)
	endif()

	# CloudCompare 2.13 uses Qt 5, while the 2.14 development line uses Qt 6.
	# Keep one plugin source tree and bind to the Qt major selected by the host.
	if(TARGET Qt6::Widgets)
		set(ALIS_QT_CORE Qt6::Core)
		set(ALIS_QT_WIDGETS Qt6::Widgets)
	elseif(TARGET Qt5::Widgets)
		set(ALIS_QT_CORE Qt5::Core)
		set(ALIS_QT_WIDGETS Qt5::Widgets)
	else()
		message(FATAL_ERROR "ALiS requires the Qt Core and Widgets targets provided by CloudCompare")
	endif()

	AddPlugin(NAME ${PROJECT_NAME})

	# Reuse the exact CSF implementation shipped in the pinned CloudCompare
	# source tree. qCSF exposes no reusable library/API target in v2.13.2, so
	# these algorithm files are compiled directly without copying or modifying
	# the third-party source. The qCSF GUI/plugin entry points stay excluded.
	set(ALIS_QCSF_DIR "${CMAKE_SOURCE_DIR}/plugins/core/Standard/qCSF" CACHE PATH "Pinned CloudCompare qCSF sources")
	if(NOT EXISTS "${ALIS_QCSF_DIR}/include/CSF.h")
		message(FATAL_ERROR "ALiS requires the bundled CloudCompare qCSF source tree")
	endif()
	add_library(ALiSCSFCore STATIC
		"${ALIS_QCSF_DIR}/include/CSF.h"
		"${ALIS_QCSF_DIR}/include/Cloth.h"
		"${ALIS_QCSF_DIR}/include/Cloud2CloudDist.h"
		"${ALIS_QCSF_DIR}/include/Particle.h"
		"${ALIS_QCSF_DIR}/include/Rasterization.h"
		"${ALIS_QCSF_DIR}/include/Vec3.h"
		"${ALIS_QCSF_DIR}/include/wlPointCloud.h"
		"${ALIS_QCSF_DIR}/src/CSF.cpp"
		"${ALIS_QCSF_DIR}/src/Cloth.cpp"
		"${ALIS_QCSF_DIR}/src/Cloud2CloudDist.cpp"
		"${ALIS_QCSF_DIR}/src/Particle.cpp"
		"${ALIS_QCSF_DIR}/src/Rasterization.cpp"
	)
	target_include_directories(ALiSCSFCore PUBLIC "${ALIS_QCSF_DIR}/include")
	target_link_libraries(ALiSCSFCore PUBLIC CCCoreLib CCPluginAPI QCC_DB_LIB ${ALIS_QT_WIDGETS})
	target_compile_features(ALiSCSFCore PUBLIC cxx_std_14)
	set_target_properties(ALiSCSFCore PROPERTIES POSITION_INDEPENDENT_CODE ON)

	add_library(ALiSAuditLogic STATIC
		include/AuditLogic.h
		include/WorkspaceLogic.h
		src/AuditLogic.cpp
		src/WorkspaceLogic.cpp
	)
	target_include_directories(ALiSAuditLogic PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
	target_compile_features(ALiSAuditLogic PUBLIC cxx_std_14)
	set_target_properties(ALiSAuditLogic PROPERTIES POSITION_INDEPENDENT_CODE ON)

	target_sources(${PROJECT_NAME} PRIVATE
		include/ProcessingPreset.h
		include/CloudProfile.h
		src/ProcessingPreset.cpp
		src/CloudProfile.cpp
		src/WorkspaceProcessing.cpp
		src/WorkspaceVegetationModel.cpp
		src/WorkspaceFeatureRanges.cpp
		include/AnnotationGeometry.h
		include/AnnotationCanvas.h
		include/AnnotationStudio.h
		src/AnnotationCanvas.cpp
		src/AnnotationStudio.cpp
		include/GroundFilter.h
		include/FeatureEngine.h
		include/SessionModel.h
		include/TerrainEngine.h
		include/WorkspaceController.h
		include/WorkspaceDock.h
		include/ModelCatalog.h
		include/ModelResultsDialog.h
		include/SettingsDialog.h
		include/ALiSPlugin.h
		src/GroundFilter.cpp
		src/FeatureEngine.cpp
		src/SessionModel.cpp
		src/TerrainEngine.cpp
		src/WorkspaceController.cpp
		src/WorkspaceDock.cpp
		src/ModelCatalog.cpp
		src/ModelResultsDialog.cpp
		src/SettingsDialog.cpp
		src/ALiSPlugin.cpp
		src/WindowsUpdates.cpp
	)
	target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
	# AddPlugin() uses CMake's plain target_link_libraries signature for this
	# target, therefore every later call for the plugin must use it as well.
	target_link_libraries(${PROJECT_NAME}
		ALiSAuditLogic
		ALiSCSFCore
		QCC_DB_LIB
		${ALIS_QT_WIDGETS}
	)
	target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_14)
	target_sources(${PROJECT_NAME} PRIVATE src/WorkspacePreparation.cpp src/SpatialBlocksDialog.cpp)
	add_executable(ALiS_prepare_block src/PrepareBlockMain.cpp src/FeatureEngine.cpp src/GroundFilter.cpp src/TerrainEngine.cpp)
	target_include_directories(ALiS_prepare_block PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
	target_link_libraries(ALiS_prepare_block PRIVATE ALiSAuditLogic ALiSCSFCore QCC_DB_LIB ${ALIS_QT_WIDGETS})
	target_compile_features(ALiS_prepare_block PRIVATE cxx_std_14)
	set(ALIS_WORKER_DEST "${CLOUDCOMPARE_DEST_FOLDER}/worker/ALiS")
	if(APPLE)
		set(ALIS_MAC_BUNDLE "${CLOUDCOMPARE_DEST_FOLDER}/CloudCompare.app/Contents")
		set(ALIS_WORKER_DEST "${ALIS_MAC_BUNDLE}/Resources/ALiS/worker")
		set_target_properties(ALiS_prepare_block PROPERTIES INSTALL_RPATH "@executable_path/../Frameworks")
		install(TARGETS ALiS_prepare_block RUNTIME DESTINATION "${ALIS_MAC_BUNDLE}/MacOS")
		get_target_property(ALIS_QMAKE Qt5::qmake IMPORTED_LOCATION)
		execute_process(COMMAND "${ALIS_QMAKE}" -query QT_INSTALL_PLUGINS OUTPUT_VARIABLE ALIS_QT_PLUGIN_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
		install(FILES "${ALIS_QT_PLUGIN_DIR}/platforms/libqminimal.dylib" DESTINATION "${ALIS_MAC_BUNDLE}/PlugIns/platforms")
	else()
		install(TARGETS ALiS_prepare_block RUNTIME DESTINATION "${CLOUDCOMPARE_DEST_FOLDER}")
	endif()
	if(WIN32)
		get_target_property(ALIS_QT_CORE_DLL ${ALIS_QT_CORE} IMPORTED_LOCATION_RELEASE)
		get_filename_component(ALIS_QT_BIN "${ALIS_QT_CORE_DLL}" DIRECTORY)
		install(FILES "${ALIS_QT_BIN}/../plugins/platforms/qminimal.dll" DESTINATION "${CLOUDCOMPARE_DEST_FOLDER}/platforms")
	endif()
	target_compile_options(${PROJECT_NAME} PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
	install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/worker/"
		DESTINATION "${ALIS_WORKER_DEST}"
		PATTERN "__pycache__" EXCLUDE
		PATTERN "*.pyc" EXCLUDE
		PATTERN "tests" EXCLUDE)

	if(ALIS_BUILD_TESTS)
		add_executable(ALiS_paged_attribute_tests tests/test_paged_attributes.cpp)
		add_executable(ALiS_process_memory_tests tests/test_process_memory_limit.cpp)
		target_include_directories(ALiS_process_memory_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_process_memory_tests PRIVATE ${ALIS_QT_CORE})
		target_compile_features(ALiS_process_memory_tests PRIVATE cxx_std_14)
		add_executable(ALiS_paged_display_tests tests/test_paged_attribute_display.cpp)
		target_include_directories(ALiS_paged_display_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_paged_display_tests PRIVATE CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_paged_display_tests PRIVATE cxx_std_14)
		target_include_directories(ALiS_paged_attribute_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_paged_attribute_tests PRIVATE ${ALIS_QT_CORE})
		target_compile_features(ALiS_paged_attribute_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.paged_attributes COMMAND ALiS_paged_attribute_tests)
			add_test(NAME ALiS.process_memory_limit COMMAND ALiS_process_memory_tests)
			add_test(NAME ALiS.paged_display COMMAND ALiS_paged_display_tests)
			if(APPLE)
				set_tests_properties(ALiS.paged_display PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
			else()
				set_tests_properties(ALiS.paged_display PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
			endif()
		endif()
		add_executable(ALiS_recovery_tests tests/test_feature_recovery.cpp)
		target_include_directories(ALiS_recovery_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_recovery_tests PRIVATE CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_recovery_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.feature_recovery COMMAND ALiS_recovery_tests)
			if(APPLE)
				set_tests_properties(ALiS.feature_recovery PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
			else()
				set_tests_properties(ALiS.feature_recovery PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
			endif()
		endif()
		add_executable(ALiS_duration_tests tests/test_duration_format.cpp)
		target_include_directories(ALiS_duration_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_duration_tests PRIVATE ${ALIS_QT_CORE})
		target_compile_features(ALiS_duration_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.duration_format COMMAND ALiS_duration_tests)
		endif()
		add_executable(ALiS_processing_tests
			tests/test_processing.cpp tests/benchmark_ground_review.cpp
			include/WorkspaceController.h include/WorkspaceDock.h include/SessionModel.h
			include/AnnotationStudio.h include/AnnotationCanvas.h
			src/WorkspaceController.cpp src/WorkspaceDock.cpp src/WorkspaceProcessing.cpp src/WorkspaceVegetationModel.cpp src/WorkspaceFeatureRanges.cpp src/ModelCatalog.cpp
			include/ModelResultsDialog.h src/ModelResultsDialog.cpp
			src/ProcessingPreset.cpp src/CloudProfile.cpp src/SessionModel.cpp
			src/FeatureEngine.cpp src/GroundFilter.cpp src/TerrainEngine.cpp
			src/AnnotationStudio.cpp src/AnnotationCanvas.cpp)
		target_include_directories(ALiS_processing_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_sources(ALiS_processing_tests PRIVATE src/WorkspacePreparation.cpp src/SpatialBlocksDialog.cpp tests/test_spatial_blocks_dialog.cpp tests/test_spatial_block_grid.cpp tests/test_real_feature_blocks.cpp)
		target_link_libraries(ALiS_processing_tests PRIVATE ALiSAuditLogic ALiSCSFCore CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		if(WIN32)
			target_link_libraries(ALiS_processing_tests PRIVATE dbghelp)
		endif()
		target_compile_features(ALiS_processing_tests PRIVATE cxx_std_14)
		target_compile_options(ALiS_processing_tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
		if(BUILD_TESTING)
			add_test(NAME ALiS.processing COMMAND ALiS_processing_tests)
			add_test(NAME ALiS.spatial_blocks COMMAND ALiS_processing_tests --spatial-blocks-regression)
			if(APPLE)
				# Use the same headless graphics backend as the other painted UI
				# tests. Qt's Mac minimal backend lacks application font support.
				set_tests_properties(ALiS.spatial_blocks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
			else()
				set_tests_properties(ALiS.spatial_blocks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
			endif()
			set_tests_properties(ALiS.processing PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
		endif()
		add_executable(ALiS_export_features tests/export_classifier_features.cpp src/FeatureEngine.cpp src/GroundFilter.cpp src/TerrainEngine.cpp)
		add_executable(ALiS_automatic_batch tests/automatic_batch.cpp src/TerrainEngine.cpp)
		add_executable(ALiS_comparison_project tests/comparison_project.cpp)
		target_include_directories(ALiS_comparison_project PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_comparison_project PRIVATE CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_comparison_project PRIVATE cxx_std_14)
		target_compile_options(ALiS_comparison_project PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
		target_include_directories(ALiS_automatic_batch PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_automatic_batch PRIVATE ALiSAuditLogic CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_automatic_batch PRIVATE cxx_std_14)
		target_compile_options(ALiS_automatic_batch PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
		add_executable(ALiS_classifier_roundtrip tests/classifier_roundtrip.cpp src/SessionModel.cpp include/SessionModel.h)
		target_include_directories(ALiS_classifier_roundtrip PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_classifier_roundtrip PRIVATE ALiSAuditLogic CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_classifier_roundtrip PRIVATE cxx_std_14)
		target_include_directories(ALiS_export_features PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_export_features PRIVATE ALiSAuditLogic ALiSCSFCore QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_export_features PRIVATE cxx_std_14)
		add_executable(ALiS_persistence_tests tests/test_persistence.cpp src/SessionModel.cpp include/SessionModel.h)
		target_include_directories(ALiS_persistence_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_persistence_tests PRIVATE ALiSAuditLogic CCPluginAPI QCC_IO_LIB QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_persistence_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.persistence COMMAND ALiS_persistence_tests)
			set_tests_properties(ALiS.persistence PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
		endif()
		add_executable(ALiS_feature_safety_tests tests/test_feature_safety.cpp src/FeatureEngine.cpp)
		target_include_directories(ALiS_feature_safety_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_feature_safety_tests PRIVATE QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_feature_safety_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.feature_safety COMMAND ALiS_feature_safety_tests)
			set_tests_properties(ALiS.feature_safety PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
		endif()
		add_executable(ALiS_annotation_tests tests/test_annotation_studio.cpp src/AnnotationStudio.cpp include/AnnotationStudio.h src/AnnotationCanvas.cpp include/AnnotationCanvas.h)
		target_include_directories(ALiS_annotation_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_annotation_tests PRIVATE ALiSAuditLogic QCC_DB_LIB ${ALIS_QT_WIDGETS})
		target_compile_features(ALiS_annotation_tests PRIVATE cxx_std_14)
		target_compile_options(ALiS_annotation_tests PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
		if(BUILD_TESTING)
			add_test(NAME ALiS.annotation COMMAND ALiS_annotation_tests)
			set_tests_properties(ALiS.annotation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
		endif()
		add_executable(ALiS_logic_tests tests/test_audit_logic.cpp)
		target_link_libraries(ALiS_logic_tests PRIVATE ALiSAuditLogic)
		target_compile_features(ALiS_logic_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.logic COMMAND ALiS_logic_tests)
		endif()
		add_executable(ALiS_workspace_logic_tests tests/test_workspace_logic.cpp)
		target_link_libraries(ALiS_workspace_logic_tests PRIVATE ALiSAuditLogic)
		target_compile_features(ALiS_workspace_logic_tests PRIVATE cxx_std_14)
		add_executable(ALiS_workspace_benchmark tests/benchmark_workspace_logic.cpp)
		target_link_libraries(ALiS_workspace_benchmark PRIVATE ALiSAuditLogic)
		target_compile_features(ALiS_workspace_benchmark PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.workspace_logic COMMAND ALiS_workspace_logic_tests)
		endif()
		add_executable(ALiS_session_tests tests/test_session_model.cpp src/SessionModel.cpp include/SessionModel.h)
		target_include_directories(ALiS_session_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_session_tests PRIVATE ALiSAuditLogic QCC_DB_LIB ${ALIS_QT_CORE})
		target_compile_features(ALiS_session_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.session COMMAND ALiS_session_tests)
		endif()
		add_executable(ALiS_ground_filter_tests
			tests/test_ground_filter.cpp
			include/GroundFilter.h
			src/GroundFilter.cpp
		)
		target_include_directories(ALiS_ground_filter_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_ground_filter_tests PRIVATE
			ALiSCSFCore
			QCC_DB_LIB
			${ALIS_QT_CORE}
			${ALIS_QT_WIDGETS}
		)
		target_compile_features(ALiS_ground_filter_tests PRIVATE cxx_std_14)
		if(BUILD_TESTING)
			add_test(NAME ALiS.ground_filters COMMAND ALiS_ground_filter_tests)
		endif()

		# Explicit, long-running real-tile runner. It consumes the deterministic
		# .qalf fixture produced by tools/prepare_e2e_fixture.py and is not added to
		# the default CTest set unless ALIS_E2E_FIXTURE is supplied.
		add_executable(ALiS_real_tile_e2e
			tests/real_tile_e2e.cpp
			include/FeatureEngine.h
			include/GroundFilter.h
			include/TerrainEngine.h
			src/FeatureEngine.cpp
			src/GroundFilter.cpp
			src/TerrainEngine.cpp
		)
		target_include_directories(ALiS_real_tile_e2e PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
		target_link_libraries(ALiS_real_tile_e2e PRIVATE
			ALiSAuditLogic
			ALiSCSFCore
			QCC_DB_LIB
			${ALIS_QT_CORE}
			${ALIS_QT_WIDGETS}
		)
		target_compile_features(ALiS_real_tile_e2e PRIVATE cxx_std_14)
		set(ALIS_E2E_FIXTURE "" CACHE FILEPATH
			"Optional prepared .qalf fixture registered as the long-running real-tile CTest")
		set(ALIS_E2E_OUTPUT_DIR "${CMAKE_BINARY_DIR}/ALiS-real-tile-results" CACHE PATH
			"Output directory used by the optional real-tile CTest")
		if(BUILD_TESTING AND ALIS_E2E_FIXTURE)
			if(NOT EXISTS "${ALIS_E2E_FIXTURE}")
				message(FATAL_ERROR "ALIS_E2E_FIXTURE does not exist: ${ALIS_E2E_FIXTURE}")
			endif()
			add_test(NAME ALiS.real_tile_e2e
				COMMAND ALiS_real_tile_e2e
					--fixture "${ALIS_E2E_FIXTURE}"
					--output-dir "${ALIS_E2E_OUTPUT_DIR}")
			set_tests_properties(ALiS.real_tile_e2e PROPERTIES
				LABELS "long;real-data;e2e"
				TIMEOUT 3600
				ENVIRONMENT "QT_QPA_PLATFORM=minimal")
		endif()
	endif()
endif()
