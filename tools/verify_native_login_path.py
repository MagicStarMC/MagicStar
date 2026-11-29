"""Reproduce allowlisted static Login evidence; never use these RVAs as runtime hooks."""

import argparse
from bisect import bisect_right
from collections import namedtuple
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys


PINNED_SHA256 = "6E87A27FFB89EA178F257C39D0718A763930366DF991DFE0A6561C19109FF7A8"
IMAGE_BASE = 0x140000000
FUNCTIONS = {
    "ctor": (0x660810, 0x661C4F, 0x821E554),
    "login_handler": (0x674E20, 0x67570C, 0x8221B44),
    "process_validated": (0x676880, 0x676D35, 0x82220E4),
    "final_verdict_candidate": (0x677160, 0x677444, 0x82223C0),
    "validator_candidate": (0x677630, 0x67865E, 0x82224C8),
    "async_authorized_candidate": (0x679770, 0x67A38C, 0x8222A0C),
    "on_authenticated": (0x67AC90, 0x67C052, 0x8222F9C),
    "handshake_handler_candidate": (0x6802F0, 0x680462, 0x8223BD0),
    "verdict_closure": (0x6A9270, 0x6A93E3, 0x822A350),
    "deferred_login_closure": (0x6B6AF0, 0x6B6B7B, 0x80DF508),
    "async_join_callbacks": (0x4A6050, 0x4A6AB1, 0x81BD7C4),
    "expiry_schedule_closure": (0x4BA6C0, 0x4BA80B, 0x81C1F68),
    "pending_expiry_candidate": (0x4A7C00, 0x4A7D59, 0x80DE594),
    "task_submission_candidate": (0xF99B90, 0xF99C66, 0x83C1704),
    "handler_destructor": (0x662F80, 0x663C4F, 0x821EB38),
    "handler_disconnect": (0x672570, 0x672AAE, 0x82214C0),
    "disconnect_key_candidate": (0x4A5A20, 0x4A5A7E, 0x80DFE00),
    "pending_disconnect_candidate": (0x4A6F40, 0x4A6F94, 0x80DDBE4),
    "verdict_completion_candidate": (0x4A7450, 0x4A7B3F, 0x81BDC1C),
    "manager_constructor_candidate": (0x4A5A80, 0x4A5C85, 0x81BD6A8),
    "manager_delete_candidate": (0x4B8440, 0x4B846B, 0x80DDDD8),
    "manager_destructor_candidate": (0x4A5EF0, 0x4A6030, 0x81BD75C),
    "task_group_factory_candidate": (0x44C0, 0x45DC, 0x80DE354),
    "task_group_constructor_candidate": (0xF98B00, 0xF98D8D, 0x80F1774),
    "task_group_delete_candidate": (0xFB7BF0, 0xFB7C1B, 0x80DDDD8),
    "task_group_destructor_candidate": (0xF98D90, 0xF99027, 0x83C13D8),
    "task_group_empty_candidate": (0xF9A410, 0xF9A472, 0x80DF618),
    "task_group_drain_candidate": (0xF99050, 0xF99345, 0x83C1444),
    "nonowner_invalidate_candidate": (0xF9CFF0, 0xF9D04A, 0x80DDBE4),
    "pending_result_factory": (0x4A6FA0, 0x4A712B, 0x81BDAC0),
    "aggregate_result_factory": (0x4E0790, 0x4E08BA, 0x80F1750),
    "aggregate_initialize": (0x4E08C0, 0x4E0AF6, 0x81CD1A4),
    "aggregate_cancel": (0x4E0C20, 0x4E0CA7, 0x80DF618),
    "aggregate_register": (0x4E0D00, 0x4E0E58, 0x81CD258),
    "aggregate_notify": (0x4E11C0, 0x4E1399, 0x81CD304),
    "callback_vector_transfer": (0x4E13D0, 0x4E14CB, 0x80DEDB4),
    "child_result_factory": (0x4DFDB0, 0x4DFF0C, 0x80DF618),
    "child_cancel": (0x4E0040, 0x4E00F5, 0x81CCFA0),
    "child_register": (0x4E0210, 0x4E0389, 0x81CD07C),
    "child_notify": (0x4DF560, 0x4DF775, 0x81CCE84),
    "continuation_factory": (0x4BA880, 0x4BA9AC, 0x81C1FFC),
    "continuation_construct": (0x4BAA20, 0x4BAB89, 0x81C2084),
    "continuation_base_construct": (0x4BB5E0, 0x4BB7AA, 0x81C2328),
    "dependency_bind": (0x4BB3C0, 0x4BB586, 0x81C2284),
    "dependency_ready": (0x4BC7A0, 0x4BC928, 0x81C2754),
    "continuation_state": (0x4BABD0, 0x4BB264, 0x81C2100),
    "verdict_task_body": (0x4BCA50, 0x4BCCC4, 0x81C27C0),
    "background_task_constructor": (0xF6C7F0, 0xF6C945, 0x83BAD64),
    "group_requeue": (0xF9BF20, 0xF9C0FB, 0x83C1ECC),
    "scheduler_queue": (0xF707C0, 0xF70834, 0x83BB7D4),
    "pool_queue": (0xF9C130, 0xF9C466, 0x83C1F38),
    "worker_queue": (0xF6E120, 0xF6E22C, 0x83BB280),
    "work_queue_insert": (0xF6D340, 0xF6D4CD, 0x83BAF64),
    "task_pair_enqueue": (0xF718E0, 0xF71A83, 0x80DEDB4),
    "scheduler_owner_gate": (0xF70210, 0xF70510, 0x80E18C4),
    "eh_login_input": (0x677110, 0x677153, 0x8222264),
    "eh_login_async_handle": (0x6770C0, 0x677103, 0x8222248),
    "eh_login_local_pair": (0x677070, 0x6770B3, 0x822222C),
    "eh_handler_terminate": (0x663C50, 0x663C6A, 0x821EB54),
    "eh_manager_terminate": (0x4A6030, 0x4A6045, 0x81BD770),
    "eh_child_unlock": (0x4E0100, 0x4E0128, 0x81CCFB8),
    "eh_child_notify_cleanup": (0x4DF7A0, 0x4DF7E7, 0x81CCEB0),
    "eh_aggregate_notify_cleanup": (0x4E13A0, 0x4E13C8, 0x81CD320),
    "eh_ready_pair_cleanup": (0x4BC930, 0x4BC952, 0x81C276C),
    "shared_pair_release": (0x47D0, 0x4819, 0x80DDBE4),
    "callback_vector_destroy": (0x117D0, 0x118A2, 0x80DED3C),
    "continuation_run": (0x4BBA40, 0x4BBC10, 0x81C2434),
    "task_execution": (0x4BC4B0, 0x4BC5DB, 0x8106E00),
    "task_body_dispatch": (0x4BC5E0, 0x4BC6EB, 0x81C26DC),
    "continuation_vector_transfer": (0xDA30, 0xDB2F, 0x80DEDB4),
    "task_result_register": (0x4BBEE0, 0x4BC15F, 0x81C25E8),
    "current_task_scope_enter": (0xF6C6E0, 0xF6C74E, 0x80DF618),
    "current_task_scope_restore": (0xF6C750, 0xF6C799, 0x80DDBE4),
    "task_complete_candidate": (0xF6CBA0, 0xF6CBCD, 0x80DDBE4),
    "final_task_factory": (0x6A7340, 0x6A746C, 0x8229B9C),
    "final_dependency_bind": (0x6A7E80, 0x6A8046, 0x8229E24),
    "final_dependency_ready": (0x6A8F80, 0x6A90DA, 0x822A2E4),
    "verdict_context_cleanup": (0x6A9200, 0x6A9270, 0x80DDDD8),
    "worker_process": (0xF6E7F0, 0xF6EAB9, 0x80DEDB4),
    "task_executor": (0xF6EC80, 0xF6EEFC, 0x83BB3E0),
    "eh_executor_run_terminate": (0xF6EF00, 0xF6EF1E, 0x83BB400),
    "eh_run_mutex_unlock": (0x4BBC90, 0x4BBCC4, 0x81C2484),
    "eh_run_tls_restore": (0x4BBC50, 0x4BBC84, 0x81C246C),
    "eh_run_scope_cleanup": (0x4BBC10, 0x4BBC44, 0x81C2454),
    "eh_dispatch_vector_cleanup": (0x4BC6F0, 0x4BC71C, 0x81C26F8),
    "shared_pair_vector_cleanup": (0x512D0, 0x513B4, 0x80DEDB4),
    "instance_initialize": (0x8A3590, 0x8A8B58, 0x8289374),
    "scheduler_constructor_candidate": (0xF6F930, 0xF6FB3D, 0x83BB644),
    "coroutine_pool_constructor_candidate": (0xF9D050, 0xF9D36C, 0x83C2230),
    "worker_constructor_candidate": (0xF6DC80, 0xF6DE5B, 0x824EA30),
    "worker_start_candidate": (0xF6E260, 0xF6E373, 0x83BB2FC),
    "worker_vector_insert": (0x21E180, 0x21E597, 0x80E3D14),
    "group_process_candidate": (0xF9BCC0, 0xF9BD67, 0x80DDBDC),
    "scheduler_coroutine_consumer": (0xF6FD30, 0xF70141, 0x83BB6F8),
    "instance_thread_start_candidate": (0x8AEB80, 0x8AEC53, 0x828B278),
    "instance_thread_entry": (0x8C34E0, 0x8C418A, 0x828EB38),
    "instance_teardown_candidate": (0x8AD120, 0x8ADC60, 0x828B020),
    "instance_teardown_thread_entry": (0x8C3320, 0x8C33BE, 0x828EAC8),
    "server_setup_candidate": (0x35FC0, 0x3FBD5, 0x80E84E0),
    "minecraft_builder_candidate": (0x67400, 0x677EF, 0x80F0BDC),
    "network_factory_construct_candidate": (0xB10350, 0xB10B04, 0x82FC2AC),
    "minecraft_constructor_candidate": (0xB10BA0, 0xB11129, 0x82FC318),
    "host_operation_closure": (0x8C08E0, 0x8C0B94, 0x828E228),
    "host_multiplayer": (0xB146E0, 0xB14D11, 0x82FCAA4),
    "network_factory_invoke": (0xB21740, 0xB21E62, 0x82FF04C),
    "handler_construct_wrapper": (0xB21F70, 0xB2221B, 0x82FF158),
    "cfg_static_dispatch": (0x79507D0, 0x79507D2, 0x95A3DD0),
    "worker_sync_consumer": (0xF6E7A0, 0xF6E7F0, 0x80DDDD8),
    "worker_thread_entry": (0xF71440, 0xF71576, 0x83BBA3C),
    "group_wait_candidate": (0xF9AC60, 0xF9B60D, 0x83C1A9C),
    "worker_run_options": (0xF6EC30, 0xF6EC5D, 0x80DDBE4),
    "worker_try_pop": (0xF6EAC0, 0xF6EBDA, 0x83BB368),
    "pool_try_pop": (0xF9D970, 0xF9DAA3, 0x83C24AC),
    "task_group_enumerate": (0xF9A570, 0xF9A9FB, 0x83C18FC),
    "eh_enumerate_pair_relock": (0xF9AA60, 0xF9AAA2, 0x83C1950),
    "eh_enumerate_callback_cleanup": (0xF9AAB0, 0xF9AB08, 0x83C1968),
    "enumerate_guard_relock": (0xF9AB10, 0xF9AB86, 0x83C1A30),
    "eh_drain_guard_unlock": (0xF993C0, 0xF993FD, 0x83C1498),
    "eh_drain_callback_cleanup": (0xF99400, 0xF99455, 0x83C14B0),
}
LEAF_RANGES = {
    "expiry_tail_closure": (0x4BA870, 0x4BA880),
    "task_owner_sentinel_check": (0xF6CB10, 0xF6CB1F),
    "task_owner_sentinel_store": (0xF6CB90, 0xF6CB9C),
    "aggregate_child_notification": (0x4E1130, 0x4E1139),
    "dependency_ready_entry": (0x4BC780, 0x4BC789),
    "task_group_accessor": (0x132420, 0x132425),
    "task_async_flag": (0x424D00, 0x424D05),
    "task_cancel_entry": (0x4BB970, 0x4BB980),
    "task_result_cancel_entry": (0x4BBE80, 0x4BBE94),
    "task_status_value": (0x834370, 0x834373),
    "task_status_complete": (0xF6CC20, 0xF6CC27),
    "final_dependency_ready_entry": (0x6A8F60, 0x6A8F69),
    "verdict_body_capture_copy": (0x23D140, 0x23D151),
    "empty_scope_cleanup": (0xB520, 0xB521),
    "scheduler_rebind_owner": (0xF707A0, 0xF707BB),
    "host_operation_construct": (0x8A3420, 0x8A3445),
    "host_operation_reference": (0x68D20, 0x68D31),
    "factory_payload_move": (0x123C0, 0x123C9),
    "worker_tls_local": (0xF6EC60, 0xF6EC7B),
    "task_tls_current": (0xF6C7D0, 0xF6C7EB),
    "task_next_pair": (0xB6220, 0xB6254),
    "task_cancel_visitor": (0xFBBA60, 0xFBBA74),
    "task_group_state_dispatch": (0xF6CB20, 0xF6CB35),
    "task_group_state_value": (0xD023C0, 0xD023C7),
    "sentinel_group_state_value": (0xB580, 0xB583),
}
ANCHORS = (
    ("on_authenticated", 0x7D91E2B, 0x67B311,
     b"ServerNetworkHandler::_onClientAuthenticated\0"),
    ("process_validated", 0x7FD5BE1, 0x676971,
     b"void __cdecl ServerNetworkHandler::_processValidatedLoginPacket(const NetworkIdentifier &, std::shared_ptr<LoginPacket>, const PlayerAuthenticationInfo &, const brstd::optional<MessToken> &)\0"),
    ("async_join_callbacks", 0x7FD191B, 0x4A6576,
     b"Bedrock::Threading::IAsyncResult<AsyncJoinFinalVerdict>::Handle __cdecl AsyncJoinTaskManager::handleAsyncJoinCallbacks(const NetworkIdentifier &, const PlayerAuthenticationInfo &, SubClientId)\0"),
    ("expiry_schedule_closure", 0x7D274C6, 0x4BA6ED,
     b"auto __cdecl AsyncJoinTaskManager::handleAsyncJoinCallbacks(const NetworkIdentifier &, const PlayerAuthenticationInfo &, SubClientId)::(anonymous class)::operator()(void) const\0"),
    ("instance_initialize", 0x7FD3C3E, 0x8A81E9,
     b"bool ServerInstance::initializeServer(ServerInstanceInitArguments &&)\0"),
    ("host_multiplayer", 0x7FD3C84, 0xB14BAE,
     b"bool Minecraft::hostMultiplayer(const std::string &, std::pair<std::unique_ptr<Level>, OwnerPtr<EntityContext>>, "
     b"const std::string &, std::unique_ptr<NetEventCallback>, int, bool, const ConnectionDefinition &, "
     b"const std::unordered_map<PackIdVersion, std::string> &, Scheduler &, TextFilteringProcessor *, "
     b"const NetworkServerConfig &, std::shared_ptr<ScriptPackSettingsCache>, ServerNetworkHandlerDependencies &&)\0"),
)
CALLS = (
    ("login_handler", 0x67551D, 0x676880),
    ("deferred_login_closure", 0x6B6B5A, 0x676880),
    ("async_authorized_candidate", 0x679B78, 0x67AC90),
    ("handshake_handler_candidate", 0x680396, 0x67AC90),
    ("verdict_closure", 0x6A93D2, 0x677160),
    ("process_validated", 0x6768D3, 0x4A6050),
    ("async_join_callbacks", 0x4A6716, 0xBA00),
    ("async_join_callbacks", 0x4A675F, 0xF99B90),
    ("expiry_schedule_closure", 0x4BA75E, 0xBA00),
    ("expiry_schedule_closure", 0x4BA78F, 0xF99B90),
    ("handler_disconnect", 0x6727BA, 0x4A5A20),
    ("handler_disconnect", 0x6727CD, 0x4A6F40),
    ("disconnect_key_candidate", 0x4A5A2F, 0x627F30),
    ("verdict_completion_candidate", 0x4A7642, 0x4E1B90),
    ("ctor", 0x6611AD, 0x4A5A80),
    ("ctor", 0x660FF5, 0x44C0),
    ("ctor", 0x6618BA, 0x44C0),
    ("manager_delete_candidate", 0x4B844B, 0x4A5EF0),
    ("manager_destructor_candidate", 0x4A5F17, 0xF9A410),
    ("manager_destructor_candidate", 0x4A5F45, 0xF99050),
    ("manager_destructor_candidate", 0x4A5FDF, 0x4A5D40),
    ("manager_destructor_candidate", 0x4A6009, 0xF9CFF0),
    ("handler_destructor", 0x6630A9, 0xF9A410),
    ("handler_destructor", 0x6630D7, 0xF99050),
    ("handler_destructor", 0x6630E3, 0xF9A410),
    ("handler_destructor", 0x663111, 0xF99050),
    ("task_group_factory_candidate", 0x45B6, 0xF98B00),
    ("task_group_delete_candidate", 0xFB7BFB, 0xF98D90),
    ("task_group_destructor_candidate", 0xF98DCF, 0xF99050),
    ("task_group_drain_candidate", 0xF99278, 0xF6CB10),
    ("task_group_drain_candidate", 0xF99288, 0xF6CB90),
    ("async_join_callbacks", 0x4A61D5, 0x4DFDB0),
    ("async_join_callbacks", 0x4A6406, 0x4A6FA0),
    ("pending_result_factory", 0x4A6FC4, 0x4E0790),
    ("pending_result_factory", 0x4A6FF2, 0x4E08C0),
    ("child_cancel", 0x4E00C8, 0x4DF560),
    ("child_notify", 0x4DF62F, 0x7970B70),
    ("aggregate_notify", 0x4E1230, 0x4E13D0),
    ("aggregate_notify", 0x4E128D, 0x7970B70),
    ("async_join_callbacks", 0x4A68DD, 0x4BA880),
    ("continuation_factory", 0x4BA8C3, 0x4BAA20),
    ("continuation_factory", 0x4BA947, 0x4BB3C0),
    ("continuation_construct", 0x4BAAD1, 0x4BB5E0),
    ("continuation_base_construct", 0x4BB60A, 0xF6C7F0),
    ("dependency_ready", 0x4BC872, 0x4BABD0),
    ("dependency_ready", 0x4BC87E, 0x132420),
    ("verdict_task_body", 0x4BCAAA, 0x4A7450),
    ("group_requeue", 0xF9BF5D, 0x424D00),
    ("group_requeue", 0xF9C0B5, 0xF707C0),
    ("scheduler_queue", 0xF707EF, 0xF9C130),
    ("pool_queue", 0xF9C3F4, 0xF6E120),
    ("worker_queue", 0xF6E170, 0xF6D340),
    ("work_queue_insert", 0xF6D40E, 0xF718E0),
    ("scheduler_owner_gate", 0xF7023B, 0x7970BB0),
    ("eh_login_input", 0x677138, 0x47D0),
    ("eh_login_async_handle", 0x6770E8, 0x47D0),
    ("eh_login_local_pair", 0x677098, 0x47D0),
    ("eh_handler_terminate", 0x663C64, 0x7970EF0),
    ("eh_manager_terminate", 0x4A603F, 0x7970EF0),
    ("eh_child_unlock", 0x4E011A, 0x7970B70),
    ("eh_child_notify_cleanup", 0x4DF7B7, 0x117D0),
    ("eh_child_notify_cleanup", 0x4DF7C0, 0x47D0),
    ("eh_aggregate_notify_cleanup", 0x4E13B7, 0x117D0),
    ("eh_ready_pair_cleanup", 0x4BC944, 0x47D0),
    ("continuation_run", 0x4BBA9F, 0x4BABD0),
    ("continuation_run", 0x4BBB03, 0xF6C6E0),
    ("continuation_run", 0x4BBB20, 0x4BC4B0),
    ("continuation_run", 0x4BBB3D, 0xF6C750),
    ("continuation_run", 0x4BBB45, 0x424D00),
    ("continuation_run", 0x4BBBD9, 0x4BABD0),
    ("task_execution", 0x4BC501, 0x4BC5E0),
    ("continuation_state", 0x4BAC2D, 0x7970B50),
    ("continuation_state", 0x4BAC5B, 0x834370),
    ("continuation_state", 0x4BACCB, 0x834370),
    ("continuation_state", 0x4BAD62, 0x834370),
    ("continuation_state", 0x4BAD8E, 0xDA30),
    ("continuation_state", 0x4BAE7F, 0x834370),
    ("continuation_state", 0x4BAEF9, 0x7970B70),
    ("continuation_state", 0x4BAF73, 0xF6C6E0),
    ("continuation_state", 0x4BB078, 0xF6CBA0),
    ("continuation_state", 0x4BB081, 0xF6C750),
    ("task_result_register", 0x4BBF17, 0x7970B50),
    ("task_result_register", 0x4BBF3F, 0xF6CC20),
    ("task_result_register", 0x4BBF4C, 0x7970B70),
    ("task_result_register", 0x4BC120, 0x7970B70),
    ("process_validated", 0x676B4B, 0x6A7340),
    ("process_validated", 0x676B91, 0xF99B90),
    ("final_task_factory", 0x6A7407, 0x6A7E80),
    ("final_dependency_bind", 0x6A7EAA, 0x7970B50),
    ("final_dependency_bind", 0x6A7F31, 0x7970B70),
    ("final_dependency_ready", 0x6A9024, 0x6A7690),
    ("final_dependency_ready", 0x6A9030, 0x132420),
    ("worker_process", 0xF6E8DA, 0xF6EC80),
    ("eh_executor_run_terminate", 0xF6EF18, 0x7970EF0),
    ("eh_run_mutex_unlock", 0x4BBCAD, 0x7970B70),
    ("eh_run_tls_restore", 0x4BBC6D, 0xF6C750),
    ("eh_run_scope_cleanup", 0x4BBC2D, 0xB520),
    ("eh_dispatch_vector_cleanup", 0x4BC709, 0x512D0),
    ("instance_initialize", 0x8A3F72, 0xF6F930),
    ("scheduler_constructor_candidate", 0xF6FAF3, 0xF9D050),
    ("scheduler_constructor_candidate", 0xF6FB1E, 0x7970BB0),
    ("coroutine_pool_constructor_candidate", 0xF9D2DF, 0xF6DC80),
    ("coroutine_pool_constructor_candidate", 0xF9D308, 0x21E180),
    ("coroutine_pool_constructor_candidate", 0xF9D33E, 0xF6E260),
    ("scheduler_owner_gate", 0xF70345, 0xF6FD30),
    ("scheduler_coroutine_consumer", 0xF6FFE5, 0x7970BB0),
    ("scheduler_coroutine_consumer", 0xF6FFFC, 0xF6E7F0),
    ("instance_thread_start_candidate", 0x8AEBA6, 0x7970BB0),
    ("instance_thread_entry", 0x8C35C1, 0x7970BB0),
    ("instance_thread_entry", 0x8C35CB, 0xF707A0),
    ("instance_thread_entry", 0x8C40A6, 0x7970B50),
    ("instance_thread_entry", 0x8C40EE, 0x7970B70),
    ("instance_thread_entry", 0x8C40FD, 0xF707A0),
    ("instance_teardown_candidate", 0x8AD1AD, 0x7970BB0),
    ("instance_teardown_candidate", 0x8AD1CE, 0x7970BC0),
    ("instance_teardown_candidate", 0x8AD2EB, 0x7970B50),
    ("instance_teardown_candidate", 0x8AD440, 0x7970BB0),
    ("instance_teardown_candidate", 0x8AD45C, 0x7970BC0),
    ("instance_teardown_candidate", 0x8AD481, 0xF707A0),
    ("instance_teardown_candidate", 0x8AD493, 0x7970B70),
    ("instance_teardown_thread_entry", 0x8C3342, 0x7970BB0),
    ("instance_teardown_thread_entry", 0x8C334C, 0xF707A0),
    ("server_setup_candidate", 0x3BD72, 0x8A3420),
    ("server_setup_candidate", 0x3BD9A, 0x8A3590),
    ("minecraft_builder_candidate", 0x67650, 0xB10350),
    ("minecraft_builder_candidate", 0x67700, 0xB10BA0),
    ("host_operation_closure", 0x8C0AED, 0xB146E0),
    ("network_factory_invoke", 0xB21BE6, 0xB21F70),
    ("handler_construct_wrapper", 0xB221E4, 0x660810),
    ("ctor", 0x66111F, 0x44C0),
    ("worker_sync_consumer", 0xF6E7BD, 0x7970BB0),
    ("worker_thread_entry", 0xF714A4, 0x7970BB0),
    ("worker_thread_entry", 0xF71516, 0xF6E7F0),
    ("group_wait_candidate", 0xF9AD42, 0x7970BB0),
    ("group_wait_candidate", 0xF9AD5F, 0xF6EC60),
    ("group_wait_candidate", 0xF9B3B4, 0xF6EC30),
    ("group_wait_candidate", 0xF9B3BF, 0xF6E7A0),
    ("task_executor", 0xF6ECC8, 0xF6EAC0),
    ("worker_try_pop", 0xF6EB4A, 0xF9D970),
    ("worker_try_pop", 0xF6EB7F, 0xF6D5A0),
    ("pool_try_pop", 0xF9D9D4, 0xF9DAF0),
    ("pool_try_pop", 0xF9D9E5, 0xF6D5A0),
    ("pool_queue", 0xF9C223, 0xF6CB80),
    ("pool_queue", 0xF9C239, 0x424D00),
    ("task_group_drain_candidate", 0xF990E9, 0xF9A570),
    ("task_group_drain_candidate", 0xF9918A, 0xF9A570),
    ("task_group_drain_candidate", 0xF99110, 0xF6C7D0),
    ("task_group_drain_candidate", 0xF99124, 0xB6220),
    ("task_group_enumerate", 0xF9A694, 0xB6220),
    ("task_group_enumerate", 0xF9A8AA, 0xB6220),
    ("task_group_enumerate", 0xF9A754, 0x7970B70),
    ("task_group_enumerate", 0xF9A820, 0x7970B50),
    ("continuation_run", 0x4BBAE3, 0xF6CB20),
    ("eh_enumerate_pair_relock", 0xF9AA80, 0x47D0),
    ("eh_enumerate_pair_relock", 0xF9AA89, 0xF9AB10),
    ("enumerate_guard_relock", 0xF9AB38, 0x7970B50),
    ("eh_drain_guard_unlock", 0xF993E6, 0x7970B70),
    ("verdict_completion_candidate", 0x4A7689, 0x4E1B90),
    ("final_verdict_candidate", 0x67732B, 0x666FB0),
)
VTABLES = ((0x7990768, 0x677630), (0x7990770, 0x679770),
           (0x7990F28, 0x674E20), (0x7991960, 0x6A9270),
           (0x7986AF0, 0x4BA6C0), (0x7986B08, 0x4BA870),
           (0x79907C0, 0x672570), (0x7985FB0, 0x4B8440), (0x79EFF20, 0xFB7BF0),
           (0x7988EC8, 0x4E0C20), (0x7988ED8, 0x4E0D00),
           (0x7988E68, 0x4E0040), (0x7988E78, 0x4E0210),
           (0x7988EF0, 0x4E1130), (0x7986BA0, 0x4BC780),
           (0x7986BD0, 0x4BCA50), (0x79EFF40, 0xF9BF20),
           (0x7986B18, 0x4BB970), (0x7986B28, 0x4BBA40),
           (0x7986B48, 0x4BBE80), (0x7986B58, 0x4BBEE0),
           (0x7991930, 0x6A8F60), (0x7991958, 0x6A9200), (0x7986BC0, 0x23D140),
           (0x79A7B88, 0x123C0), (0x79A7B98, 0xB21740), (0x799B770, 0x8C08E0),
           (0x79F0820, 0xFBBA60), (0x79F0850, 0xFBBA60), (0x79EFF48, 0xD023C0),
           (0x79EEFC8, 0xB580), (0x79EEFD8, 0xB520))
IMPORT_THUNKS = (
    (0x7970E80, 0x80D8080, b"VCRUNTIME140.dll", b"__CxxFrameHandler3"),
    (0x7970EF0, 0x80D80B0, b"VCRUNTIME140.dll", b"__std_terminate"),
    (0x7970BB0, 0x80D77E0, b"MSVCP140.dll", b"_Thrd_id"),
    (0x7970B50, 0x80D7798, b"MSVCP140.dll", b"_Mtx_lock"),
    (0x7970B70, 0x80D77A8, b"MSVCP140.dll", b"_Mtx_unlock"),
    (0x7970BC0, 0x80D77E8, b"MSVCP140.dll", b"_Thrd_join"),
)
Instruction = namedtuple("Instruction", "raw mnemonic operands")


class EvidenceError(Exception):
    pass


def require(condition, code="evidence_mismatch"):
    if not condition:
        raise EvidenceError(code)


class PEImage:
    """Only file-backed PE64 RVAs and the declared exception directory are readable."""

    def __init__(self, content):
        self.content = content
        self.sections = []
        require(len(content) >= 64 and content[:2] == b"MZ", "invalid_pe")
        pe = self.unpack("<I", 0x3C)[0]
        require(self.bytes_at(pe, 4) == b"PE\0\0", "invalid_pe")
        machine, count, _, _, _, optional_size, _ = self.unpack("<HHIIIHH", pe + 4)
        require(machine == 0x8664, "unsupported_architecture")
        require(0 < count <= 96 and optional_size >= 144, "invalid_pe")
        optional = pe + 24
        self.bytes_at(optional, optional_size)
        require(self.unpack("<H", optional)[0] == 0x20B, "unsupported_architecture")
        self.image_base = self.unpack("<Q", optional + 24)[0]
        image_size, headers_size = self.unpack("<II", optional + 56)
        directories = self.unpack("<I", optional + 108)[0]
        require(4 <= directories <= (optional_size - 112) // 8, "invalid_pe")
        table = optional + optional_size
        require(table + count * 40 <= headers_size <= len(content), "invalid_pe")
        require(headers_size <= image_size <= 0xFFFFFFFF, "invalid_pe")
        for index in range(count):
            entry = table + index * 40
            self.bytes_at(entry, 40)
            virtual_size, rva, raw_size, raw = self.unpack("<IIII", entry + 8)
            require(virtual_size > 0 and rva >= headers_size, "invalid_sections")
            require(rva + max(virtual_size, raw_size) <= image_size, "invalid_sections")
            require(raw_size == 0 or raw >= headers_size, "invalid_sections")
            self.bytes_at(raw, raw_size)
            section = (rva, virtual_size, raw, raw_size)
            for other_rva, other_size, other_raw, other_raw_size in self.sections:
                require(rva + max(virtual_size, raw_size) <= other_rva or
                        other_rva + max(other_size, other_raw_size) <= rva, "invalid_sections")
                require(not raw_size or not other_raw_size or raw + raw_size <= other_raw or
                        other_raw + other_raw_size <= raw, "invalid_sections")
            self.sections.append(section)
        exception_rva, exception_size = self.unpack("<II", optional + 112 + 3 * 8)
        require(0 < exception_size <= 12000000 and exception_size % 12 == 0,
                "invalid_exception_directory")
        exception = self.read(exception_rva, exception_size)
        self.functions = {}
        previous_end = 0
        for start, end, unwind in struct.iter_unpack("<III", exception):
            require(0 < start < end and start >= previous_end and unwind != 0,
                    "invalid_function_range")
            self.read(start, end - start)
            self.read(unwind, 4)
            self.functions[start] = (start, end, unwind)
            previous_end = end

    def bytes_at(self, offset, size):
        require(0 <= offset <= len(self.content) and 0 <= size <= len(self.content) - offset,
                "truncated_image")
        return self.content[offset:offset + size]

    def unpack(self, format_string, offset):
        return struct.unpack(format_string, self.bytes_at(offset, struct.calcsize(format_string)))

    def read(self, rva, size):
        require(rva >= 0 and size > 0 and rva + size <= 0x100000000, "unmapped_rva")
        matches = [(raw + rva - start) for start, virtual, raw, count in self.sections
                   if start <= rva and rva + size <= start + min(virtual, count)]
        require(len(matches) == 1, "unmapped_rva")
        return self.bytes_at(matches[0], size)

    def import_at(self, slot):
        def name_at(rva):
            value = bytearray()
            for index in range(256):
                byte = self.read(rva + index, 1)[0]
                if byte == 0:
                    return bytes(value)
                value.append(byte)
            raise EvidenceError("invalid_imports")

        optional = self.unpack("<I", 0x3C)[0] + 24
        directory, size = self.unpack("<II", optional + 120)
        require(20 <= size <= 65536, "invalid_imports")
        descriptors = self.read(directory, size)
        matches = []
        terminated = False
        for offset in range(0, size - 19, 20):
            original, stamp, chain, dll, first = struct.unpack_from("<5I", descriptors, offset)
            if (original, stamp, chain, dll, first) == (0, 0, 0, 0, 0):
                terminated = True
                break
            if first > slot or (slot - first) % 8 or (slot - first) // 8 >= 4096:
                continue
            require(original != 0 and dll != 0, "invalid_imports")
            for index in range((slot - first) // 8 + 1):
                target = struct.unpack("<Q", self.read(original + index * 8, 8))[0]
                if target == 0:
                    break
            else:
                require(target < 0x100000000, "invalid_imports")
                matches.append((name_at(dll), name_at(target + 2)))
        require(terminated and len(matches) == 1, "invalid_imports")
        return matches[0]


def read_fh3(pe, start):
    """Read the fixed x64 FH3 format from the installed MSVC ehdata.h contract."""
    require(start in pe.functions, "invalid_eh_metadata")
    unwind = pe.functions[start][2]
    header = pe.read(unwind, 4)
    require(header[0] & 7 == 1 and header[0] >> 3 == 3, "invalid_eh_metadata")
    tail = unwind + 4 + ((header[2] + 1) // 2) * 4
    handler, info = struct.unpack("<II", pe.read(tail, 8))
    require(handler == 0x7970E80, "invalid_eh_metadata")
    magic, count, actions, tries, try_map, ip_count, ip_map, frame, types, flags = struct.unpack(
        "<10I", pe.read(info, 40))
    require(magic == 0x19930522 and 0 < count <= 256 and 0 < ip_count <= 512 and
            tries <= 64 and flags == 1 and types == 0, "invalid_eh_metadata")
    unwind_map = list(struct.iter_unpack("<iI", pe.read(actions, count * 8)))
    for state, (previous, action) in enumerate(unwind_map):
        require(-1 <= previous < state and (action == 0 or action in pe.functions), "invalid_eh_metadata")
    ip_states = list(struct.iter_unpack("<Ii", pe.read(ip_map, ip_count * 8)))
    require(ip_states[0][0] == start and all(-1 <= state < count for _, state in ip_states), "invalid_eh_metadata")
    require(all(a[0] < b[0] for a, b in zip(ip_states, ip_states[1:])), "invalid_eh_metadata")
    for ip, _ in ip_states:
        pe.read(ip, 1)
    if tries:
        for low, high, catch_high, catches, handlers in struct.iter_unpack("<5i", pe.read(try_map, tries * 20)):
            require(0 <= low <= high < catch_high < count and 0 < catches <= 64, "invalid_eh_metadata")
            pe.read(handlers, catches * 20)
    else:
        require(try_map == 0, "invalid_eh_metadata")
    return {"info_rva": info, "actions": unwind_map, "ip_states": ip_states,
            "frame_offset": frame, "try_block_count": tries}


def parse_instructions(output, pe, start, end):
    require(len(output) <= 2000000, "invalid_disassembly")
    instructions = {}
    cursor = start
    pattern = re.compile(r"^\s*([0-9a-fA-F]+):\s+((?:[0-9a-fA-F]{2}\s+)+)\s*(\S+)\s*(.*?)\s*$")
    for line in output.splitlines():
        match = pattern.match(line)
        if not match:
            # LLVM headings and symbol labels are harmless; a malformed instruction is not.
            require(not re.match(r"^\s*(?:0x)?[0-9a-fA-F]+:", line), "invalid_disassembly")
            continue
        address = int(match[1], 16) - pe.image_base
        raw = bytes.fromhex(match[2])
        require(address == cursor and 0 < len(raw) <= 15 and address + len(raw) <= end,
                "invalid_instruction_boundaries")
        require(pe.read(address, len(raw)) == raw, "invalid_disassembly")
        operands = re.sub(r"\s+<[^>]*>", "", match[4].split("#", 1)[0])
        operands = re.sub(r"\s+", "", operands).lower()
        mnemonic = match[3].lower()
        # Keep LLVM as the decoder, but never accept its undecodable-byte placeholders.
        require(re.fullmatch(r"[a-z][a-z0-9]*", mnemonic) and
                mnemonic not in {"bad", "invalid", "unknown"}, "invalid_disassembly")
        instructions[address] = Instruction(raw, mnemonic, operands)
        cursor += len(raw)
    require(cursor == end, "invalid_instruction_boundaries")
    return instructions


def disassemble(pe, image, objdump, start, end):
    try:
        completed = subprocess.run(
            [str(objdump), "--disassemble", f"--start-address={pe.image_base + start:#x}",
             f"--stop-address={pe.image_base + end:#x}", str(image)],
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=20, check=False)
    except subprocess.TimeoutExpired:
        raise EvidenceError("disassembler_timeout") from None
    except OSError:
        raise EvidenceError("disassembler_failed") from None
    require(completed.returncode == 0, "disassembler_failed")
    try:
        output = completed.stdout.decode("utf-8", errors="strict")
    except UnicodeError:
        raise EvidenceError("invalid_disassembly") from None
    return parse_instructions(output, pe, start, end)


def verify_evidence(pe, image, objdump):
    require(pe.image_base == IMAGE_BASE)
    decoded = {}
    for label, bounds in FUNCTIONS.items():
        require(pe.functions.get(bounds[0]) == bounds)
        decoded[label] = disassemble(pe, image, objdump, *bounds[:2])

    def instruction(label, site, mnemonic, operands=None):
        item = decoded[label].get(site)
        require(item is not None and item.mnemonic == mnemonic)
        require(operands is None or item.operands == operands)
        return item

    def rip(label, site, mnemonic, target, suffix):
        item = instruction(label, site, mnemonic)
        require(re.fullmatch(r"-?0x[0-9a-f]+\(%rip\)" + re.escape(suffix), item.operands))
        displacement = struct.unpack("<i", item.raw[-4:])[0]
        require(site + len(item.raw) + displacement == target)

    def branch(label, site, mnemonic, target):
        instruction(label, site, mnemonic, f"{IMAGE_BASE + target:#x}")
        require(target in decoded[label])

    def atomic_count(label, site, mnemonic, operands):
        # This LLVM prints LOCK separately; the prefix must belong to the following operation.
        prefix = instruction(label, site, "lock", "")
        require(prefix.raw == b"\xf0")
        instruction(label, site + 1, mnemonic, operands)

    def cfg_call(label, site):
        item = instruction(label, site, "callq")
        require(re.fullmatch(r"\*-?0x[0-9a-f]+\(%rip\)", item.operands))
        require(site + len(item.raw) + struct.unpack("<i", item.raw[-4:])[0] == 0x80D20F0)

    for label, rva, site, expected in ANCHORS:
        require(pe.read(rva, len(expected)) == expected)
        suffix = {"async_join_callbacks": ",%rdi", "expiry_schedule_closure": ",%rdx"}.get(label, ",%rax")
        rip(label, site, "leaq", rva, suffix)
    for label, site, target in CALLS:
        item = instruction(label, site, "callq", f"{IMAGE_BASE + target:#x}")
        require(len(item.raw) == 5 and item.raw[0] == 0xE8)
        require(site + 5 + struct.unpack("<i", item.raw[1:])[0] == target)
    for site, target in VTABLES:
        require(struct.unpack("<Q", pe.read(site, 8))[0] == IMAGE_BASE + target)
    for site, target, following, operands in (
        (0x660910, 0x7990750, 0x660917, "%rax,(%rdx)"),
        (0x66091A, 0x7990780, 0x660921, "%rax,0x10(%rdx)"),
    ):
        rip("ctor", site, "leaq", target, ",%rax")
        instruction("ctor", following, "movq", operands)
    for site, mnemonic, operands in (
        (0x674E4C, "leaq", "-0x10(%rcx),%rdi"),
        (0x674E57, "movq", "(%r8),%r9"),
        (0x674E5A, "movq", "-0x10(%rcx),%rax"),
        (0x674E5E, "movq", "0x18(%rax),%rax"),
        (0x674E62, "leaq", "-0x48(%rbp),%rdx"),
        (0x674E66, "movq", "%rdi,%rcx"),
        (0x674E69, "movq", "%rsi,%r8"),
        (0x674E72, "movzbl", "0xf8(%rbp),%eax"),
        (0x674E79, "cmpb", "$0x1,%al"),
    ):
        instruction("login_handler", site, mnemonic, operands)
    branch("login_handler", 0x674E7B, "jne", 0x67554A)
    # The indirect target is the CFG dispatch mechanism, not the validator body.
    item = instruction("login_handler", 0x674E6C, "callq")
    require(item.operands.startswith("*"))
    require(re.fullmatch(r"\*-?0x[0-9a-f]+\(%rip\)", item.operands))
    require(0x674E6C + len(item.raw) + struct.unpack("<i", item.raw[-4:])[0] == 0x80D20F0)
    rip("process_validated", 0x676A53, "leaq", 0x7991950, ",%rax")
    instruction("process_validated", 0x676A5A, "movq", "%rax,0x4d0(%rbp)")
    for site, mnemonic, operands in (
        (0x677184, "movq", "%rcx,%rdi"),
        (0x677195, "cmpb", "$0x1,0x30(%rax)"),
        (0x67719B, "movq", "%r8,%r14"),
        (0x67719E, "movzbl", "0x8(%rdx),%eax"),
        (0x6771A2, "cmpl", "$0x1,%eax"),
        (0x6771A7, "testl", "%eax,%eax"),
        (0x6771AF, "movq", "(%rdx),%r8"),
        (0x6771B2, "movq", "(%rdi),%rax"),
        (0x6771B5, "movq", "0x20(%rax),%rax"),
        (0x6771CC, "movq", "%rdi,%rcx"),
        (0x6771CF, "movq", "%rsi,%rdx"),
        (0x6771D2, "movq", "%r14,%r9"),
        (0x6771D5, "callq", "*%r10"),
    ):
        instruction("final_verdict_candidate", site, mnemonic, operands)
    for site, mnemonic, target in ((0x677199, "jne", 0x6771DD),
                                   (0x6771A5, "je", 0x67720C),
                                   (0x6771A9, "jne", 0x677398)):
        branch("final_verdict_candidate", site, mnemonic, target)
    rip("final_verdict_candidate", 0x6771B9, "movq", 0x80D20F0, ",%r10")
    # The actual final closure excludes generic subclient paths; this does not prove its callees non-reentrant.
    for label, sites in (
        ("verdict_closure", (
            (0x6A928D, "movq", "0x8(%rcx),%rsi"),
            (0x6A929B, "testb", "%al,%al"),
            (0x6A929F, "movq", "(%rsi),%rdi"),
            (0x6A9309, "movq", "(%rsi),%rdi"),
            (0x6A935B, "movq", "(%rsi),%rdi"),
            (0x6A938C, "leaq", "0x8(%rsi),%r9"),
            (0x6A9390, "movq", "0xb8(%rsi),%rax"),
            (0x6A9397, "addq", "$0xc8,%rsi"),
            (0x6A939E, "movq", "0x38(%rax),%rax"),
            (0x6A93A2, "movq", "%rax,0x40(%rbp)"),
            (0x6A93A6, "movb", "$0x0,0x48(%rbp)"),
            (0x6A93C3, "movb", "$0x0,0x20(%rsp)"),
            (0x6A93C8, "leaq", "0x40(%rbp),%rdx"),
            (0x6A93CC, "movq", "%rdi,%rcx"),
            (0x6A93CF, "movq", "%rsi,%r8"),
            (0x6A93D7, "nop", ""),
            (0x6A93D8, "addq", "$0x150,%rsp"),
            (0x6A93DF, "popq", "%rdi"),
            (0x6A93E0, "popq", "%rsi"),
            (0x6A93E1, "popq", "%rbp"),
            (0x6A93E2, "retq", ""),
        )),
        ("final_verdict_candidate", (
            (0x677160, "pushq", "%rbp"),
            (0x677161, "pushq", "%r15"),
            (0x677163, "pushq", "%r14"),
            (0x677165, "pushq", "%r12"),
            (0x677167, "pushq", "%rsi"),
            (0x677168, "pushq", "%rdi"),
            (0x677169, "pushq", "%rbx"),
            (0x67716A, "subq", "$0xb0,%rsp"),
            (0x677171, "leaq", "0x80(%rsp),%rbp"),
            (0x67718E, "movzbl", "0x90(%rbp),%ebx"),
            (0x6771DD, "cmpb", "$0x4,(%rax)"),
            (0x67731C, "movq", "%rdi,%rcx"),
            (0x67731F, "movq", "%rsi,%rdx"),
            (0x677322, "movl", "%ebx,%r8d"),
            (0x677325, "movl", "$0x76,%r9d"),
            (0x67736F, "testb", "%bl,%bl"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("verdict_closure", 0x6A929D, "je", 0x6A92BE),
        ("final_verdict_candidate", 0x6771D8, "jmp", 0x677398),
        ("final_verdict_candidate", 0x6771E0, "je", 0x677398),
        ("final_verdict_candidate", 0x677338, "jb", 0x67736F),
        ("final_verdict_candidate", 0x677371, "je", 0x677398),
    ):
        branch(label, site, mnemonic, target)
    instruction("validator_candidate", 0x6776E6, "movl", "0x30(%r14),%r12d")
    rip("validator_candidate", 0x6776EA, "movl", 0x79838EC, ",%esi")
    instruction("validator_candidate", 0x6776F5, "cmpl", "%esi,%r12d")
    require(struct.unpack("<i", pe.read(0x79838EC, 4))[0] == 975)

    for label, (start, end) in LEAF_RANGES.items():
        require(all(end <= begin or start >= stop for begin, stop, _ in pe.functions.values()))
        decoded[label] = disassemble(pe, image, objdump, start, end)
    for label, site, mnemonic, operands in (
        ("process_validated", 0x6768AD, "movq", "%r9,%rdi"),
        ("process_validated", 0x6768B0, "movq", "%r8,0x5a8(%rbp)"),
        ("process_validated", 0x6768B7, "movq", "%rdx,%rbx"),
        ("process_validated", 0x6768BD, "movq", "0x460(%rcx),%rcx"),
        ("process_validated", 0x6768C4, "movb", "$0x0,0x20(%rsp)"),
        ("process_validated", 0x6768C9, "leaq", "0x590(%rbp),%rdx"),
        ("process_validated", 0x6768D0, "movq", "%rbx,%r8"),
        ("async_join_callbacks", 0x4A6698, "movq", "0x220(%rbp),%r15"),
        ("async_join_callbacks", 0x4A669F, "movq", "0x80(%r15),%rbx"),
        ("async_join_callbacks", 0x4A66A6, "movq", "0x198(%rbp),%rsi"),
        ("async_join_callbacks", 0x4A66CB, "movq", "%rcx,0x140(%rbp)"),
        ("async_join_callbacks", 0x4A66D2, "movq", "%r15,0x148(%rbp)"),
        ("async_join_callbacks", 0x4A66D9, "movq", "%rsi,0x150(%rbp)"),
        ("async_join_callbacks", 0x4A66EE, "leaq", "0x140(%rbp),%r15"),
        ("async_join_callbacks", 0x4A66F5, "movq", "%r15,0x28(%rsp)"),
        ("async_join_callbacks", 0x4A6713, "movq", "%rbx,%rdx"),
        ("async_join_callbacks", 0x4A6755, "leaq", "0x180(%rbp),%rdx"),
        ("async_join_callbacks", 0x4A675C, "movq", "%rbx,%rcx"),
        ("expiry_schedule_closure", 0x4BA6DE, "movq", "0x8(%rcx),%rax"),
        ("expiry_schedule_closure", 0x4BA6E2, "movq", "0x10(%rcx),%rcx"),
        ("expiry_schedule_closure", 0x4BA6E6, "movq", "0x80(%rax),%rsi"),
        ("expiry_schedule_closure", 0x4BA72A, "movq", "%rdx,-0x50(%rbp)"),
        ("expiry_schedule_closure", 0x4BA72E, "movq", "%rax,-0x48(%rbp)"),
        ("expiry_schedule_closure", 0x4BA732, "movq", "%rcx,-0x40(%rbp)"),
        ("expiry_schedule_closure", 0x4BA741, "leaq", "-0x50(%rbp),%rax"),
        ("expiry_schedule_closure", 0x4BA745, "movq", "%rax,0x28(%rsp)"),
        ("expiry_schedule_closure", 0x4BA75B, "movq", "%rsi,%rdx"),
        ("expiry_schedule_closure", 0x4BA788, "leaq", "0x40(%rbp),%rdx"),
        ("expiry_schedule_closure", 0x4BA78C, "movq", "%rsi,%rcx"),
        ("expiry_tail_closure", 0x4BA870, "movq", "0x8(%rcx),%rax"),
        ("expiry_tail_closure", 0x4BA874, "movq", "0x10(%rcx),%rdx"),
        ("expiry_tail_closure", 0x4BA878, "movq", "%rax,%rcx"),
        ("pending_expiry_candidate", 0x4A7D0F, "cmpq", "%rdi,%rsi"),
        ("pending_expiry_candidate", 0x4A7D14, "movq", "0x18(%rsi),%rcx"),
        ("pending_expiry_candidate", 0x4A7D18, "movq", "(%rcx),%rax"),
        ("pending_expiry_candidate", 0x4A7D1B, "movq", "0x8(%rax),%rax"),
        ("pending_expiry_candidate", 0x4A7D25, "testl", "%eax,%eax"),
        ("pending_expiry_candidate", 0x4A7D37, "movq", "0x18(%rsi),%rcx"),
        ("pending_expiry_candidate", 0x4A7D3B, "movq", "(%rcx),%rax"),
        ("pending_expiry_candidate", 0x4A7D3E, "movq", "0x18(%rax),%rax"),
        ("pending_expiry_candidate", 0x4A7D56, "jmpq", "*%rdx"),
    ):
        instruction(label, site, mnemonic, operands)
    rip("async_join_callbacks", 0x4A66C4, "leaq", 0x7986AE0, ",%rcx")
    rip("expiry_schedule_closure", 0x4BA723, "leaq", 0x7986AF8, ",%rdx")
    item = instruction("expiry_tail_closure", 0x4BA87B, "jmp", "0x1404a7c00")
    require(len(item.raw) == 5 and item.raw[0] == 0xE9)
    require(0x4BA880 + struct.unpack("<i", item.raw[1:])[0] == 0x4A7C00)
    branch("pending_expiry_candidate", 0x4A7D12, "je", 0x4A7D29)
    branch("pending_expiry_candidate", 0x4A7D27, "je", 0x4A7D37)
    cfg_call("pending_expiry_candidate", 0x4A7D1F)
    rip("pending_expiry_candidate", 0x4A7D42, "movq", 0x80D20F0, ",%rdx")

    for label, site, mnemonic, operands in (
        ("deferred_login_closure", 0x6B6AF4, "movq", "%rcx,%rdx"),
        ("deferred_login_closure", 0x6B6B06, "movq", "0x8(%rcx),%rcx"),
        ("deferred_login_closure", 0x6B6B12, "movq", "0xc8(%rdx),%rax"),
        ("deferred_login_closure", 0x6B6B19, "testq", "%rax,%rax"),
        ("deferred_login_closure", 0x6B6B22, "movq", "0xc8(%rdx),%rax"),
        ("deferred_login_closure", 0x6B6B2B, "xorl", "%eax,%eax"),
        ("deferred_login_closure", 0x6B6B3B, "movq", "0xc0(%rdx),%r10"),
        ("deferred_login_closure", 0x6B6B42, "movq", "%r10,0x30(%rsp)"),
        ("deferred_login_closure", 0x6B6B47, "movq", "%rax,0x38(%rsp)"),
        ("deferred_login_closure", 0x6B6B55, "leaq", "0x30(%rsp),%r8"),
        ("process_validated", 0x676905, "movq", "0x5a8(%rbp),%rcx"),
        ("process_validated", 0x67690C, "movq", "0x8(%rcx),%rax"),
        ("process_validated", 0x676910, "testq", "%rax,%rax"),
        ("process_validated", 0x676919, "movq", "0x8(%rcx),%rax"),
        ("process_validated", 0x67691F, "xorl", "%eax,%eax"),
        ("process_validated", 0x676921, "movq", "(%rcx),%rcx"),
        ("process_validated", 0x676924, "movq", "%rcx,0x2f8(%rbp)"),
        ("process_validated", 0x67692B, "movq", "%rax,0x300(%rbp)"),
        ("process_validated", 0x676C71, "movq", "0x300(%rbp),%rsi"),
        ("process_validated", 0x676CDF, "movq", "0x5a8(%rbp),%rax"),
        ("process_validated", 0x676CE6, "movq", "0x8(%rax),%rsi"),
        ("task_submission_candidate", 0xF99BA3, "movq", "%rdx,-0x8(%rbp)"),
        ("task_submission_candidate", 0xF99BA7, "movl", "0xb0(%rcx),%eax"),
        ("task_submission_candidate", 0xF99BAD, "cmpl", "$0x1,%eax"),
        ("task_submission_candidate", 0xF99BB6, "cmpl", "$0x3,%eax"),
        ("task_submission_candidate", 0xF99BBB, "cmpl", "$0x2,%eax"),
        ("task_submission_candidate", 0xF99BEE, "movq", "-0x8(%rbp),%rdx"),
        ("task_submission_candidate", 0xF99BF2, "movq", "0x8(%rdx),%rax"),
        ("task_submission_candidate", 0xF99BF6, "testq", "%rax,%rax"),
        ("task_submission_candidate", 0xF99BFF, "movq", "0x8(%rdx),%rax"),
        ("task_submission_candidate", 0xF99C05, "xorl", "%eax,%eax"),
        ("task_submission_candidate", 0xF99C07, "movq", "(%rdx),%rdx"),
        ("task_submission_candidate", 0xF99C0A, "movq", "%rdx,-0x20(%rbp)"),
        ("task_submission_candidate", 0xF99C0E, "movq", "%rax,-0x18(%rbp)"),
        ("task_submission_candidate", 0xF99C12, "movq", "(%rcx),%rax"),
        ("task_submission_candidate", 0xF99C15, "movq", "0x20(%rax),%rax"),
        ("task_submission_candidate", 0xF99C19, "leaq", "-0x20(%rbp),%rdx"),
        ("task_submission_candidate", 0xF99C1D, "xorl", "%r8d,%r8d"),
        ("task_submission_candidate", 0xF99C26, "movq", "-0x8(%rbp),%rax"),
        ("task_submission_candidate", 0xF99C2A, "movq", "0x8(%rax),%rsi"),
    ):
        instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("deferred_login_closure", 0x6B6B1C, "je", 0x6B6B2B),
        ("deferred_login_closure", 0x6B6B29, "jmp", 0x6B6B2D),
        ("process_validated", 0x676913, "je", 0x67691F),
        ("process_validated", 0x67691D, "jmp", 0x676921),
        ("task_submission_candidate", 0xF99BB0, "je", 0xF99C26),
        ("task_submission_candidate", 0xF99BB9, "je", 0xF99BD6),
        ("task_submission_candidate", 0xF99BBE, "jne", 0xF99BE7),
        ("task_submission_candidate", 0xF99BF9, "je", 0xF99C05),
        ("task_submission_candidate", 0xF99C03, "jmp", 0xF99C07),
    ):
        branch(label, site, mnemonic, target)
    atomic_count("deferred_login_closure", 0x6B6B1E, "incl", "0x8(%rax)")
    atomic_count("process_validated", 0x676915, "incl", "0x8(%rax)")
    atomic_count("task_submission_candidate", 0xF99BFB, "incl", "0x8(%rax)")
    cfg_call("task_submission_candidate", 0xF99C20)
    # These three normal-path control-block releases share the same instruction layout.
    # This says nothing about EH cleanup or whether a captured manager remains alive.
    for label, site in (("process_validated", 0x676C78), ("process_validated", 0x676CEA),
                        ("task_submission_candidate", 0xF99C2E)):
        instruction(label, site, "testq", "%rsi,%rsi")
        branch(label, site + 3, "je", site + 48)
        atomic_count(label, site + 5, "decl", "0x8(%rsi)")
        branch(label, site + 9, "jne", site + 48)
        instruction(label, site + 11, "movq", "(%rsi),%rax")
        instruction(label, site + 14, "movq", "(%rax),%rax")
        instruction(label, site + 17, "movq", "%rsi,%rcx")
        cfg_call(label, site + 20)
        atomic_count(label, site + 26, "decl", "0xc(%rsi)")
        branch(label, site + 30, "jne", site + 48)
        instruction(label, site + 32, "movq", "(%rsi),%rax")
        instruction(label, site + 35, "movq", "0x8(%rax),%rax")
        instruction(label, site + 39, "movq", "%rsi,%rcx")
        cfg_call(label, site + 42)

    for label, site, mnemonic, operands in (
        ("handler_disconnect", 0x67259C, "movq", "%rcx,%rsi"),
        ("handler_disconnect", 0x6725E4, "leaq", "-0x10(%rsi),%rdi"),
        ("handler_disconnect", 0x6727AD, "leaq", "0xb0(%rbp),%rcx"),
        ("handler_disconnect", 0x6727B4, "movq", "%r15,%rdx"),
        ("handler_disconnect", 0x6727B7, "xorl", "%r8d,%r8d"),
        ("handler_disconnect", 0x6727BF, "movq", "0x450(%rsi),%rcx"),
        ("handler_disconnect", 0x6727C6, "movq", "0xb0(%rbp),%rdx"),
        ("disconnect_key_candidate", 0x4A5A2C, "movq", "%rdx,%rcx"),
        ("disconnect_key_candidate", 0x4A5A71, "movq", "%rdx,(%rsi)"),
        ("pending_disconnect_candidate", 0x4A6F45, "movq", "0x40(%rcx),%rax"),
        ("pending_disconnect_candidate", 0x4A6F49, "movq", "(%rax),%rsi"),
        ("pending_disconnect_candidate", 0x4A6F60, "cmpq", "0x30(%rsi),%rdx"),
        ("pending_disconnect_candidate", 0x4A6F66, "movq", "(%rsi),%rsi"),
        ("pending_disconnect_candidate", 0x4A6F69, "cmpq", "%rax,%rsi"),
        ("pending_disconnect_candidate", 0x4A6F74, "cmpq", "%rax,%rsi"),
        ("pending_disconnect_candidate", 0x4A6F79, "movq", "0x18(%rsi),%rcx"),
        ("pending_disconnect_candidate", 0x4A6F7D, "movq", "(%rcx),%rax"),
        ("pending_disconnect_candidate", 0x4A6F80, "movq", "0x18(%rax),%rax"),
        ("pending_disconnect_candidate", 0x4A6F8A, "movb", "$0x1,0x28(%rsi)"),
        ("verdict_completion_candidate", 0x4A75AE, "cmpq", "%r11,%rbx"),
        ("verdict_completion_candidate", 0x4A75B3, "cmpb", "$0x1,0x28(%rbx)"),
        ("verdict_completion_candidate", 0x4A75C0, "movb", "$0x4,-0x30(%rbp)"),
        ("verdict_completion_candidate", 0x4A7636, "cmpq", "0x40(%rdi),%rbx"),
        ("verdict_completion_candidate", 0x4A7647, "movq", "0x40(%rbp),%rax"),
        ("verdict_completion_candidate", 0x4A764B, "movb", "$0x0,0x30(%rax)"),
        ("verdict_completion_candidate", 0x4A764F, "movzbl", "-0x30(%rbp),%ecx"),
        ("verdict_completion_candidate", 0x4A7653, "movb", "%cl,(%rax)"),
        ("ctor", 0x6611A3, "movq", "%rax,%rcx"),
        ("ctor", 0x6611A6, "movq", "%rax,0x210(%rbp)"),
        ("ctor", 0x6611B9, "movq", "0x210(%rbp),%rax"),
        ("ctor", 0x6611C0, "movq", "%rax,0x460(%r15)"),
        ("manager_constructor_candidate", 0x4A5AA0, "movq", "%rcx,%rsi"),
        ("manager_constructor_candidate", 0x4A5AE9, "movq", "%rax,(%rsi)"),
        ("manager_constructor_candidate", 0x4A5B4A, "movq", "-0x40(%rbp),%rcx"),
        ("manager_constructor_candidate", 0x4A5B4E, "movq", "(%rcx),%rax"),
        ("manager_constructor_candidate", 0x4A5B51, "movq", "$0x0,(%rcx)"),
        ("manager_constructor_candidate", 0x4A5B58, "movq", "%rax,0x80(%rdi)"),
        ("handler_destructor", 0x6630A2, "movq", "0x468(%rsi),%rcx"),
        ("handler_destructor", 0x6630AE, "testb", "%al,%al"),
        ("handler_destructor", 0x6630DC, "movq", "0x458(%rsi),%rcx"),
        ("handler_destructor", 0x6630E8, "testb", "%al,%al"),
        ("manager_destructor_candidate", 0x4A5F03, "movq", "%rcx,%rsi"),
        ("manager_destructor_candidate", 0x4A5F0D, "movq", "%rax,(%rcx)"),
        ("manager_destructor_candidate", 0x4A5F10, "movq", "0x80(%rcx),%rcx"),
        ("manager_destructor_candidate", 0x4A5F1C, "testb", "%al,%al"),
        ("manager_destructor_candidate", 0x4A5F20, "movq", "0x80(%rsi),%rcx"),
        ("manager_destructor_candidate", 0x4A5FDB, "leaq", "0x38(%rsi),%rcx"),
        ("manager_destructor_candidate", 0x4A6006, "movq", "%rsi,%rcx"),
        ("nonowner_invalidate_candidate", 0xF9CFFF, "movq", "0x8(%rcx),%rax"),
        ("nonowner_invalidate_candidate", 0xF9D003, "movb", "$0x0,(%rax)"),
        ("task_group_factory_candidate", 0x45AD, "movq", "%r12,%rcx"),
        ("task_group_factory_candidate", 0x45BB, "movq", "-0x8(%rbp),%rax"),
        ("task_group_factory_candidate", 0x45BF, "movq", "%rax,(%rsi)"),
        ("task_group_constructor_candidate", 0xF98B22, "movq", "%rax,(%rcx)"),
        ("task_group_destructor_candidate", 0xF98DA4, "movq", "%rcx,%rsi"),
        ("task_group_destructor_candidate", 0xF98DAE, "movq", "%rax,(%rcx)"),
        ("task_group_empty_candidate", 0xF9A436, "cmpq", "$0x0,0xb8(%rdi)"),
        ("task_group_empty_candidate", 0xF9A43E, "sete", "%bl"),
        ("task_group_empty_candidate", 0xF9A449, "movl", "%ebx,%eax"),
        ("task_group_drain_candidate", 0xF990B8, "movl", "0xb0(%rsi),%eax"),
        ("task_group_drain_candidate", 0xF990BE, "movl", "%eax,0x34(%rbp)"),
        ("task_group_drain_candidate", 0xF990C1, "movl", "$0x2,%eax"),
        ("task_group_drain_candidate", 0xF990C6, "xchgl", "%eax,0xb0(%rsi)"),
        ("task_group_drain_candidate", 0xF991C7, "movq", "0x10(%rax),%rax"),
        ("task_group_drain_candidate", 0xF9920A, "cmpq", "$0x0,0xb8(%rsi)"),
        ("task_group_drain_candidate", 0xF99218, "movl", "0x34(%rbp),%eax"),
        ("task_group_drain_candidate", 0xF9921B, "xchgl", "%eax,0xb0(%rsi)"),
        ("task_group_drain_candidate", 0xF9926C, "movq", "0xb8(%rsi),%rcx"),
        ("task_group_drain_candidate", 0xF99273, "testq", "%rcx,%rcx"),
        ("task_group_drain_candidate", 0xF9927D, "testb", "%al,%al"),
        ("task_group_drain_candidate", 0xF99281, "movq", "0xb8(%rsi),%rcx"),
        ("task_group_drain_candidate", 0xF9928D, "xorps", "%xmm0,%xmm0"),
        ("task_group_drain_candidate", 0xF99290, "movq", "0xc0(%rsi),%rdi"),
        ("task_group_drain_candidate", 0xF99297, "movups", "%xmm0,0xb8(%rsi)"),
        ("task_owner_sentinel_check", 0xF6CB17, "cmpq", "%rax,0x10(%rcx)"),
        ("task_owner_sentinel_check", 0xF6CB1B, "sete", "%al"),
        ("task_owner_sentinel_check", 0xF6CB1E, "retq", ""),
        ("task_owner_sentinel_store", 0xF6CB97, "movq", "%rax,0x10(%rcx)"),
        ("task_owner_sentinel_store", 0xF6CB9B, "retq", ""),
    ):
        instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("pending_disconnect_candidate", 0x4A6F4F, "je", 0x4A6F74),
        ("pending_disconnect_candidate", 0x4A6F64, "je", 0x4A6F74),
        ("pending_disconnect_candidate", 0x4A6F6C, "jne", 0x4A6F60),
        ("pending_disconnect_candidate", 0x4A6F77, "je", 0x4A6F6E),
        ("verdict_completion_candidate", 0x4A75B1, "je", 0x4A75BD),
        ("verdict_completion_candidate", 0x4A75B7, "jne", 0x4A767C),
        ("verdict_completion_candidate", 0x4A763A, "je", 0x4A7647),
        ("handler_destructor", 0x6630B0, "jne", 0x6630DC),
        ("handler_destructor", 0x6630EA, "jne", 0x663116),
        ("manager_destructor_candidate", 0x4A5F1E, "jne", 0x4A5F4A),
        ("task_group_drain_candidate", 0xF99212, "jne", 0xF99110),
        ("task_group_drain_candidate", 0xF99173, "je", 0xF9926C),
        ("task_group_drain_candidate", 0xF99276, "je", 0xF99218),
        ("task_group_drain_candidate", 0xF9927F, "jne", 0xF99218),
        ("task_group_drain_candidate", 0xF992A1, "je", 0xF99218),
        ("task_group_drain_candidate", 0xF992AB, "jne", 0xF99218),
    ):
        branch(label, site, mnemonic, target)
    for label, site, target in (
        ("manager_constructor_candidate", 0x4A5AE2, 0x7985FB0),
        ("manager_destructor_candidate", 0x4A5F06, 0x7985FB0),
        ("task_group_constructor_candidate", 0xF98B1B, 0x79EFF20),
        ("task_group_destructor_candidate", 0xF98DA7, 0x79EFF20),
        ("task_owner_sentinel_check", 0xF6CB10, 0x99C4F30),
        ("task_owner_sentinel_store", 0xF6CB90, 0x99C4F30),
    ):
        rip(label, site, "leaq", target, ",%rax")
    for label, load, field, check, branch_site, skip, table, slot, flag, call in (
        ("handler_destructor", 0x6633FA, "0x468(%rsi),%rcx", 0x663401, 0x663404, 0x663417, 0x663406, 0x663409, 0x66340C, 0x663411),
        ("handler_destructor", 0x663417, "0x460(%rsi),%rcx", 0x66341E, 0x663421, 0x663434, 0x663423, 0x663426, 0x663429, 0x66342E),
        ("handler_destructor", 0x663434, "0x458(%rsi),%rcx", 0x66343B, 0x66343E, 0x663451, 0x663440, 0x663443, 0x663446, 0x66344B),
        ("manager_destructor_candidate", 0x4A5FBE, "0x80(%rsi),%rcx", 0x4A5FC5, 0x4A5FC8, 0x4A5FDB, 0x4A5FCA, 0x4A5FCD, 0x4A5FD0, 0x4A5FD5),
    ):
        instruction(label, load, "movq", field)
        instruction(label, check, "testq", "%rcx,%rcx")
        branch(label, branch_site, "je", skip)
        instruction(label, table, "movq", "(%rcx),%rax")
        instruction(label, slot, "movq", "(%rax),%rax")
        instruction(label, flag, "movl", "$0x1,%edx")
        cfg_call(label, call)
    cfg_call("pending_disconnect_candidate", 0x4A6F84)
    cfg_call("task_group_drain_candidate", 0xF991CB)
    atomic_count("task_group_drain_candidate", 0xF992A7, "decl", "0x8(%rdi)")
    atomic_count("nonowner_invalidate_candidate", 0xF9D00F, "decl", "0x8(%rsi)")
    atomic_count("nonowner_invalidate_candidate", 0xF9D024, "decl", "0xc(%rsi)")

    # Drain cancellation and its current-task escape do not retain raw Login capture owners.
    for label, sites in (
        ("task_group_drain_candidate", (
            (0xF99076, "movq", "%rcx,%rsi"),
            (0xF990D3, "movq", "%rax,-0x60(%rbp)"),
            (0xF990D7, "leaq", "-0x60(%rbp),%r8"),
            (0xF990DB, "movq", "%r8,-0x28(%rbp)"),
            (0xF990DF, "leaq", "0x40(%rbp),%rdi"),
            (0xF990E3, "movq", "%rsi,%rcx"),
            (0xF990E6, "movq", "%rdi,%rdx"),
            (0xF990EE, "leaq", "0x20(%rbp),%rbx"),
            (0xF990F9, "leaq", "-0x20(%rbp),%r14"),
            (0xF99115, "movq", "0xb8(%rsi),%rcx"),
            (0xF9911C, "cmpq", "%rcx,%rax"),
            (0xF99121, "movq", "%rbx,%rdx"),
            (0xF99129, "movq", "0x20(%rbp),%r12"),
            (0xF99170, "testq", "%r12,%r12"),
            (0xF99179, "movq", "%r13,-0x20(%rbp)"),
            (0xF9917D, "movq", "%r14,0x18(%rbp)"),
            (0xF99181, "movq", "%rsi,%rcx"),
            (0xF99184, "movq", "%rdi,%rdx"),
            (0xF99187, "movq", "%r14,%r8"),
        )),
        ("task_tls_current", (
            (0xF6C7D6, "movq", "%gs:0x58,%rcx"),
            (0xF6C7DF, "movq", "(%rcx,%rax,8),%rax"),
            (0xF6C7E3, "movq", "0xc58(%rax),%rax"),
            (0xF6C7EA, "retq", ""),
        )),
        ("task_next_pair", (
            (0xB6220, "movq", "%rdx,%rax"),
            (0xB6223, "xorps", "%xmm0,%xmm0"),
            (0xB6226, "movups", "%xmm0,(%rdx)"),
            (0xB6229, "movq", "0x28(%rcx),%rdx"),
            (0xB622D, "testq", "%rdx,%rdx"),
            (0xB6236, "movq", "0x28(%rcx),%rdx"),
            (0xB623A, "movq", "0x20(%rcx),%rcx"),
            (0xB623E, "movq", "%rcx,(%rax)"),
            (0xB6241, "movq", "%rdx,0x8(%rax)"),
            (0xB6245, "retq", ""),
            (0xB6246, "xorl", "%edx,%edx"),
            (0xB6248, "movq", "0x20(%rcx),%rcx"),
            (0xB624C, "movq", "%rcx,(%rax)"),
            (0xB624F, "movq", "%rdx,0x8(%rax)"),
            (0xB6253, "retq", ""),
        )),
        ("task_group_enumerate", (
            (0xF9A58F, "movq", "%rdx,%rsi"),
            (0xF9A592, "movq", "%rcx,%rdi"),
            (0xF9A59D, "movq", "%r8,-0x38(%rbp)"),
            (0xF9A615, "movq", "0xc0(%rdi),%rax"),
            (0xF9A61C, "testq", "%rax,%rax"),
            (0xF9A630, "movq", "0xb8(%rdi),%rcx"),
            (0xF9A63E, "movq", "%rcx,0xd0(%rdi)"),
            (0xF9A645, "movq", "%rax,0xd8(%rdi)"),
            (0xF9A690, "leaq", "-0x30(%rbp),%rdx"),
            (0xF9A699, "movaps", "-0x30(%rbp),%xmm0"),
            (0xF9A6AB, "movups", "%xmm0,0xe0(%rdi)"),
            (0xF9A720, "leaq", "-0x30(%rbp),%rbx"),
            (0xF9A73A, "movq", "%rsi,-0x40(%rbp)"),
            (0xF9A73E, "movq", "(%rsi),%rcx"),
            (0xF9A759, "movb", "$0x0,0x8(%rsi)"),
            (0xF9A75D, "movq", "0xd0(%rdi),%rax"),
            (0xF9A768, "movq", "0xd8(%rdi),%rcx"),
            (0xF9A76F, "testq", "%rcx,%rcx"),
            (0xF9A778, "movq", "0xd8(%rdi),%rcx"),
            (0xF9A790, "xorl", "%ecx,%ecx"),
            (0xF9A792, "movq", "%rax,-0x30(%rbp)"),
            (0xF9A796, "movq", "%rcx,-0x28(%rbp)"),
            (0xF9A79A, "movq", "-0x38(%rbp),%rax"),
            (0xF9A79E, "movq", "0x38(%rax),%rcx"),
            (0xF9A7AB, "movq", "(%rcx),%rax"),
            (0xF9A7AE, "movq", "0x10(%rax),%rax"),
            (0xF9A7B2, "movq", "%rbx,%rdx"),
            (0xF9A7BB, "movq", "-0x28(%rbp),%r14"),
            (0xF9A800, "movq", "-0x40(%rbp),%r12"),
            (0xF9A804, "movq", "(%r12),%r14"),
            (0xF9A81D, "movq", "%r14,%rcx"),
            (0xF9A83B, "movb", "$0x1,0x8(%r12)"),
            (0xF9A841, "movups", "0xe0(%rdi),%xmm0"),
            (0xF9A848, "movq", "0xe0(%rdi),%rcx"),
            (0xF9A85A, "movups", "%xmm0,0xd0(%rdi)"),
            (0xF9A89A, "testq", "%rcx,%rcx"),
        )),
        ("task_cancel_visitor", (
            (0xFBBA60, "movq", "(%rdx),%rcx"),
            (0xFBBA63, "movq", "(%rcx),%rax"),
            (0xFBBA66, "movq", "0x8(%rax),%rax"),
            (0xFBBA71, "jmpq", "*%rdx"),
        )),
        ("task_group_state_dispatch", (
            (0xF6CB20, "movq", "0x10(%rcx),%rcx"),
            (0xF6CB24, "movq", "(%rcx),%rax"),
            (0xF6CB27, "movq", "0x28(%rax),%rax"),
            (0xF6CB32, "jmpq", "*%rdx"),
        )),
        ("task_group_state_value", (
            (0xD023C0, "movl", "0xb0(%rcx),%eax"),
            (0xD023C6, "retq", ""),
        )),
        ("sentinel_group_state_value", (
            (0xB580, "xorl", "%eax,%eax"),
            (0xB582, "retq", ""),
        )),
        ("continuation_run", (
            (0x4BBAE0, "movq", "%rsi,%rcx"),
            (0x4BBAE8, "movl", "%eax,%ebx"),
            (0x4BBAEA, "cmpl", "$0x1,%eax"),
            (0x4BBAF3, "cmpl", "$0x2,%ebx"),
            (0x4BBBC7, "movl", "$0x4,%r12d"),
            (0x4BBBDE, "movl", "%ebx,%eax"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("task_group_drain_candidate", 0xF9911F, "jne", 0xF99179),
        ("task_next_pair", 0xB6230, "je", 0xB6246),
        ("task_group_enumerate", 0xF9A61F, "je", 0xF9A62E),
        ("task_group_enumerate", 0xF9A772, "je", 0xF9A790),
        ("task_group_enumerate", 0xF9A77F, "jmp", 0xF9A792),
        ("task_group_enumerate", 0xF9A8A1, "je", 0xF9A730),
        ("continuation_run", 0x4BBAED, "je", 0x4BBBBD),
        ("continuation_run", 0x4BBAF6, "je", 0x4BBBC7),
    ):
        branch(label, site, mnemonic, target)
    rip("task_group_drain_candidate", 0xF990CC, "leaq", 0x79F0810, ",%rax")
    rip("task_group_drain_candidate", 0xF990F2, "leaq", 0x79F0840, ",%r13")
    rip("task_tls_current", 0xF6C7D0, "movl", 0x9B57FB0, ",%eax")
    rip("task_cancel_visitor", 0xFBBA6A, "movq", 0x80D20F0, ",%rdx")
    rip("task_group_state_dispatch", 0xF6CB2B, "movq", 0x80D20F0, ",%rdx")
    require(struct.unpack("<Q", pe.read(0x99C4F30, 8))[0] == IMAGE_BASE + 0x79EEFA0)
    atomic_count("task_next_pair", 0xB6232, "incl", "0x8(%rdx)")
    atomic_count("task_group_enumerate", 0xF9A621, "incl", "0x8(%rax)")
    atomic_count("task_group_enumerate", 0xF9A774, "incl", "0x8(%rcx)")
    atomic_count("task_group_enumerate", 0xF9A7C4, "decl", "0x8(%r14)")
    cfg_call("task_group_enumerate", 0xF9A7B5)

    for thunk, slot, dll, symbol in IMPORT_THUNKS:
        raw = pe.read(thunk, 6)
        require(raw[:2] == b"\xff\x25" and thunk + 6 + struct.unpack("<i", raw[2:])[0] == slot)
        require(pe.import_at(slot) == (dll, symbol))
    for label, site, target, suffix in (
        ("aggregate_result_factory", 0x4E07D1, 0x7988EB0, ",%rax"),
        ("child_result_factory", 0x4DFE70, 0x7988E50, ",%rax"),
        ("aggregate_initialize", 0x4E0977, 0x7988EE0, ",%r12"),
        ("dependency_bind", 0x4BB4F6, 0x7986B90, ",%rax"),
    ):
        rip(label, site, "leaq", target, suffix)
    for label, site, target in (("aggregate_child_notification", 0x4E1134, 0x4E11C0),
                                ("dependency_ready_entry", 0x4BC784, 0x4BC7A0)):
        item = instruction(label, site, "jmp", f"{IMAGE_BASE + target:#x}")
        require(item.raw[0] == 0xE9 and len(item.raw) == 5 and
                site + 5 + struct.unpack("<i", item.raw[1:])[0] == target)
    for label, site, mnemonic, operands in (
        ("aggregate_result_factory", 0x4E07D8, "movq", "%rax,0x10(%rbx)"),
        ("aggregate_result_factory", 0x4E0822, "movq", "%r14,(%rsi)"),
        ("child_result_factory", 0x4DFE77, "movq", "%rax,0x10(%rdi)"),
        ("child_result_factory", 0x4DFE7B, "movq", "%rbx,(%rsi)"),
        ("child_result_factory", 0x4DFE7E, "movq", "%rdi,0x8(%rsi)"),
        ("pending_result_factory", 0x4A700C, "movq", "%rax,(%rsi)"),
        ("pending_result_factory", 0x4A700F, "movq", "%rdi,0x8(%rsi)"),
        ("aggregate_cancel", 0x4E0C43, "movl", "0x68(%rsi),%ebx"),
        ("aggregate_cancel", 0x4E0C4E, "testl", "%ebx,%ebx"),
        ("aggregate_cancel", 0x4E0C5A, "movq", "0x90(%rsi),%rdi"),
        ("aggregate_cancel", 0x4E0C61, "movq", "0x98(%rsi),%rsi"),
        ("aggregate_cancel", 0x4E0C70, "movq", "(%rdi),%rcx"),
        ("aggregate_cancel", 0x4E0C76, "movq", "0x18(%rax),%rax"),
        ("child_cancel", 0x4E0076, "cmpl", "$0x0,0x18(%rsi)"),
        ("child_cancel", 0x4E008B, "movl", "$0x2,0x18(%rsi)"),
        ("child_cancel", 0x4E00C1, "leaq", "-0x28(%rbp),%rdx"),
        ("child_cancel", 0x4E00C5, "movq", "%rsi,%rcx"),
        ("child_register", 0x4E0261, "movl", "0x18(%rsi),%eax"),
        ("child_register", 0x4E02CA, "movq", "0x78(%rsi),%rdx"),
        ("child_register", 0x4E0341, "addq", "$0x40,0x78(%rsi)"),
        ("child_notify", 0x4DF5F1, "movq", "0x70(%rdi),%rbx"),
        ("child_notify", 0x4DF5F9, "movq", "$0x0,0x70(%rdi)"),
        ("child_notify", 0x4DF609, "movq", "$0x0,0x78(%rdi)"),
        ("child_notify", 0x4DF615, "movq", "$0x0,0x80(%rdi)"),
        ("child_notify", 0x4DF650, "movq", "0x10(%rax),%rax"),
        ("child_notify", 0x4DF654, "movq", "%rdi,%rdx"),
        ("aggregate_initialize", 0x4E08F7, "movl", "%edx,0x68(%rcx)"),
        ("aggregate_initialize", 0x4E0917, "sarq", "$0x4,%rax"),
        ("aggregate_initialize", 0x4E091B, "movq", "%rax,0x70(%rdi)"),
        ("aggregate_initialize", 0x4E09B2, "movq", "%r12,-0x50(%rbp)"),
        ("aggregate_initialize", 0x4E09B6, "movq", "%rbx,-0x48(%rbp)"),
        ("aggregate_initialize", 0x4E09BA, "movq", "%rsi,-0x40(%rbp)"),
        ("aggregate_initialize", 0x4E09C9, "movq", "0x28(%rax),%rax"),
        ("aggregate_child_notification", 0x4E1130, "movq", "0x8(%rcx),%rcx"),
        ("aggregate_notify", 0x4E120A, "decq", "0x70(%rsi)"),
        ("aggregate_notify", 0x4E1222, "movl", "0x6c(%rsi),%eax"),
        ("aggregate_notify", 0x4E1225, "movl", "%eax,0x68(%rsi)"),
        ("aggregate_notify", 0x4E1228, "leaq", "0x78(%rsi),%rdx"),
        ("aggregate_notify", 0x4E122C, "leaq", "-0x20(%rbp),%rcx"),
        ("aggregate_notify", 0x4E12B0, "movq", "0x10(%rax),%rax"),
        ("aggregate_notify", 0x4E12B4, "movq", "%rsi,%rdx"),
        ("callback_vector_transfer", 0x4E1480, "movq", "(%rdi),%rax"),
        ("callback_vector_transfer", 0x4E1483, "movq", "%rax,(%rsi)"),
        ("callback_vector_transfer", 0x4E148A, "movq", "%rax,0x8(%rsi)"),
        ("callback_vector_transfer", 0x4E1492, "movq", "%rax,0x10(%rsi)"),
        ("callback_vector_transfer", 0x4E1499, "movups", "%xmm0,(%rdi)"),
        ("callback_vector_transfer", 0x4E149C, "movq", "$0x0,0x10(%rdi)"),
        ("async_join_callbacks", 0x4A68C0, "movb", "$0x0,0x20(%rsp)"),
        ("continuation_factory", 0x4BA8A8, "movzbl", "0x40(%rbp),%eax"),
        ("continuation_factory", 0x4BA8B0, "movb", "%al,-0x9(%rbp)"),
        ("continuation_factory", 0x4BA8BC, "leaq", "-0x9(%rbp),%r9"),
        ("continuation_construct", 0x4BAABA, "movzbl", "(%rbx),%r9d"),
        ("background_task_constructor", 0xF6C815, "movb", "%r9b,0x8(%rcx)"),
        ("dependency_bind", 0x4BB4FD, "movq", "%rax,-0x50(%rbp)"),
        ("dependency_bind", 0x4BB501, "movq", "%rdi,-0x48(%rbp)"),
        ("dependency_bind", 0x4BB505, "movq", "%rsi,-0x40(%rbp)"),
        ("dependency_bind", 0x4BB514, "movq", "0x28(%rax),%rax"),
        ("dependency_ready_entry", 0x4BC780, "addq", "$0x8,%rcx"),
        ("dependency_ready", 0x4BC7BE, "movq", "0x8(%rcx),%rdx"),
        ("dependency_ready", 0x4BC7D0, "testl", "%eax,%eax"),
        ("dependency_ready", 0x4BC7D4, "leal", "0x1(%rax),%r8d"),
        ("dependency_ready", 0x4BC7D9, "cmpxchgl", "%r8d,0x8(%rdx)"),
        ("dependency_ready", 0x4BC811, "cmpl", "$0x2,%eax"),
        ("dependency_ready", 0x4BC81A, "cmpl", "$0x1,%eax"),
        ("dependency_ready", 0x4BC867, "movl", "$0x1,%edx"),
        ("dependency_ready", 0x4BC8D4, "movq", "0x20(%rcx),%r9"),
        ("dependency_ready", 0x4BC8DF, "xorl", "%r8d,%r8d"),
        ("task_group_accessor", 0x132420, "movq", "0x10(%rcx),%rax"),
        ("task_group_accessor", 0x132424, "retq", ""),
        ("task_async_flag", 0x424D00, "movzbl", "0x8(%rcx),%eax"),
        ("task_async_flag", 0x424D04, "retq", ""),
        ("scheduler_queue", 0xF707D3, "movq", "0x50(%rcx),%rcx"),
        ("scheduler_queue", 0xF707EC, "xorl", "%r8d,%r8d"),
        ("worker_queue", 0xF6E16D, "xorl", "%r8d,%r8d"),
        ("work_queue_insert", 0xF6D36A, "testb", "%bl,%bl"),
        ("work_queue_insert", 0xF6D404, "leaq", "0xa0(%rdi),%rcx"),
        ("task_pair_enqueue", 0xF71A09, "movq", "(%rdx),%r9"),
        ("task_pair_enqueue", 0xF71A0C, "movq", "%r9,(%rcx,%r8)"),
        ("task_pair_enqueue", 0xF71A10, "movq", "0x8(%rdx),%r9"),
        ("task_pair_enqueue", 0xF71A14, "movq", "%r9,0x8(%rcx,%r8)"),
        ("task_pair_enqueue", 0xF71A19, "movups", "%xmm0,(%rdx)"),
        ("scheduler_owner_gate", 0xF70240, "cmpl", "%eax,0x60(%rsi)"),
        ("scheduler_owner_gate", 0xF70243, "setne", "%al"),
        ("scheduler_owner_gate", 0xF7024C, "orb", "%al,%cl"),
    ):
        instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("aggregate_cancel", 0x4E0C50, "je", 0x4E0C5A),
        ("aggregate_cancel", 0x4E0C87, "jne", 0x4E0C70),
        ("child_cancel", 0x4E007A, "je", 0x4E008B),
        ("child_notify", 0x4DF664, "jne", 0x4DF640),
        ("aggregate_notify", 0x4E120E, "je", 0x4E1222),
        ("dependency_ready", 0x4BC7C5, "je", 0x4BC8EB),
        ("dependency_ready", 0x4BC7D2, "je", 0x4BC7F4),
        ("dependency_ready", 0x4BC7DE, "jne", 0x4BC7D0),
        ("dependency_ready", 0x4BC814, "je", 0x4BC89D),
        ("dependency_ready", 0x4BC81D, "jne", 0x4BC8B2),
        ("dependency_ready", 0x4BC879, "je", 0x4BC8EB),
        ("group_requeue", 0xF9BF64, "je", 0xF9C016),
        ("work_queue_insert", 0xF6D370, "je", 0xF6D3E3),
        ("scheduler_owner_gate", 0xF7024E, "jne", 0xF704E8),
    ):
        branch(label, site, mnemonic, target)
    require(instruction("dependency_ready", 0x4BC7D8, "lock", "").raw == b"\xf0")
    for label, site in (("aggregate_cancel", 0x4E0C7A), ("child_notify", 0x4DF657),
                        ("aggregate_initialize", 0x4E09D0), ("aggregate_notify", 0x4E12B7),
                        ("dependency_bind", 0x4BB518), ("dependency_ready", 0x4BC8E5)):
        cfg_call(label, site)

    eh_reports = []
    for label, expected_info, required_actions, protected_sites in (
        ("process_validated", 0x8222280, {0: (-1, 0x677110), 1: (0, 0x6770C0), 12: (1, 0x677070)},
         ((0x6768D3, 0), (0x67693F, 12), (0x676B91, 4))),
        ("handler_destructor", 0x821EB64, {0: (-1, 0x663C50)}, ((0x6630D7, 0),)),
        ("manager_destructor_candidate", 0x81BD77C, {0: (-1, 0x4A6030)}, ((0x4A5F45, 0),)),
        ("child_cancel", 0x81CCFC4, {0: (-1, 0x4E0100)}, ((0x4E00C8, 0),)),
        ("child_notify", 0x81CCEC0, {1: (-1, 0x4DF7A0)}, ((0x4DF657, 1),)),
        ("aggregate_notify", 0x81CD330, {0: (-1, 0x4E13A0)}, ((0x4E12B7, 0),)),
        ("dependency_ready", 0x81C2778, {0: (-1, 0x4BC930)}, ((0x4BC8E5, 0),)),
        ("task_body_dispatch", 0x81C270C, {0: (-1, 0x4BC6F0)}, ((0x4BC60D, 0),)),
        ("continuation_run", 0x81C249C,
         {0: (-1, 0x4BBC90), 1: (-1, 0x4BBC50), 2: (1, 0x4BBC10)}, ((0x4BBB20, 2), (0x4BBBD9, -1))),
        ("task_executor", 0x83BB428, {0: (-1, 0xF6EF00)}, ((0xF6EDD7, 0),)),
        ("task_group_enumerate", 0x83C1980, {2: (-1, 0xF9AAB0), 3: (2, 0xF9AA60)},
         ((0xF9A7B5, 3),)),
        ("task_group_drain_candidate", 0x83C14C8, {1: (-1, 0xF99400), 2: (1, 0xF993C0)},
         ((0xF990E9, 2), (0xF9918A, 2))),
    ):
        metadata = read_fh3(pe, FUNCTIONS[label][0])
        require(metadata["info_rva"] == expected_info)
        checked_no_catch = label in ("task_body_dispatch", "continuation_run", "task_executor",
                                     "task_group_enumerate", "task_group_drain_candidate")
        if checked_no_catch:
            require(metadata["try_block_count"] == 0)
        if label in ("task_group_enumerate", "task_group_drain_candidate"):
            require(metadata["frame_offset"] == (0x48 if label == "task_group_enumerate" else 0xD0))
        require(all(index < len(metadata["actions"]) and metadata["actions"][index] == action
                    for index, action in required_actions.items()))
        starts = [ip for ip, _ in metadata["ip_states"]]
        for site, expected_state in protected_sites:
            item = instruction(label, site, "callq")
            # x64 EH maps use ControlPc-1; entries may sit inside a call encoding.
            ip = site + len(item.raw) - 1
            index = bisect_right(starts, ip) - 1
            require(index >= 0 and metadata["ip_states"][index][1] == expected_state)
        eh_reports.append({"label": label, "func_info_rva": hex(expected_info),
                           "scope": "selected-actions-and-call-states",
                           "proves_all_cleanup_paths": False,
                           "try_block_count": metadata["try_block_count"],
                           "checked_no_local_catch": checked_no_catch,
                           "state_count": len(metadata["actions"]),
                           "checked_actions": [{"state": index, "to_state": previous, "action_rva": hex(action)}
                                               for index, (previous, action) in required_actions.items()],
                           "protected_call_states": [{"call_rva": hex(site), "state": state}
                                                     for site, state in protected_sites]})
    for label, site, mnemonic, operands in (
        ("eh_login_input", 0x677125, "leaq", "0x80(%rdx),%rbp"),
        ("eh_login_input", 0x677131, "movq", "0x5a8(%rbp),%rcx"),
        ("eh_login_async_handle", 0x6770E1, "leaq", "0x590(%rbp),%rcx"),
        ("eh_login_local_pair", 0x677091, "leaq", "0x2f8(%rbp),%rcx"),
        ("eh_child_unlock", 0x4E0110, "cmpb", "$0x1,-0x9(%rbp)"),
        ("eh_child_unlock", 0x4E0116, "movq", "-0x18(%rbp),%rcx"),
        ("eh_child_notify_cleanup", 0x4DF7B3, "leaq", "-0x20(%rbp),%rcx"),
        ("eh_child_notify_cleanup", 0x4DF7BC, "leaq", "-0x38(%rbp),%rcx"),
        ("eh_aggregate_notify_cleanup", 0x4E13B3, "leaq", "-0x20(%rbp),%rcx"),
        ("eh_ready_pair_cleanup", 0x4BC940, "leaq", "-0x20(%rbp),%rcx"),
        ("shared_pair_release", 0x47D5, "movq", "0x8(%rcx),%rsi"),
        ("callback_vector_destroy", 0x11810, "addq", "$0x40,%rdi"),
        ("callback_vector_destroy", 0x11819, "movq", "0x38(%rdi),%rcx"),
        ("callback_vector_destroy", 0x1182B, "movq", "0x20(%rax),%rax"),
    ):
        instruction(label, site, mnemonic, operands)
    atomic_count("shared_pair_release", 0x47DE, "decl", "0x8(%rsi)")
    atomic_count("shared_pair_release", 0x47F3, "decl", "0xc(%rsi)")
    cfg_call("shared_pair_release", 0x47ED)
    for label, sites in (
        ("eh_enumerate_pair_relock", (
            (0xF9AA73, "leaq", "0x60(%rdx),%rbp"),
            (0xF9AA7C, "leaq", "-0x30(%rbp),%rcx"),
            (0xF9AA85, "leaq", "-0x40(%rbp),%rcx"),
        )),
        ("enumerate_guard_relock", (
            (0xF9AB24, "movq", "(%rcx),%rdi"),
            (0xF9AB27, "movq", "(%rdi),%rsi"),
            (0xF9AB2A, "testq", "%rsi,%rsi"),
            (0xF9AB2F, "cmpb", "$0x1,0x8(%rdi)"),
            (0xF9AB35, "movq", "%rsi,%rcx"),
            (0xF9AB3D, "testl", "%eax,%eax"),
            (0xF9AB41, "cmpl", "$0x7fffffff,0x4c(%rsi)"),
            (0xF9AB4A, "movb", "$0x1,0x8(%rdi)"),
        )),
        ("eh_drain_guard_unlock", (
            (0xF993D5, "leaq", "0x80(%rdx),%rbp"),
            (0xF993DC, "cmpb", "$0x1,0x48(%rbp)"),
            (0xF993E2, "movq", "0x40(%rbp),%rcx"),
        )),
        ("eh_enumerate_callback_cleanup", (
            (0xF9AAC3, "leaq", "0x60(%rdx),%rbp"),
            (0xF9AACC, "movq", "-0x38(%rbp),%rsi"),
            (0xF9AAD0, "movq", "0x38(%rsi),%rcx"),
            (0xF9AAD4, "testq", "%rcx,%rcx"),
            (0xF9AAD9, "cmpq", "%rsi,%rcx"),
            (0xF9AADC, "setne", "%dl"),
            (0xF9AADF, "movq", "(%rcx),%rax"),
            (0xF9AAE2, "movq", "0x20(%rax),%rax"),
            (0xF9AAEC, "movq", "$0x0,0x38(%rsi)"),
        )),
        ("eh_drain_callback_cleanup", (
            (0xF99415, "leaq", "0x80(%rdx),%rbp"),
            (0xF9941C, "movq", "0x38(%rbp),%rsi"),
            (0xF99420, "movq", "0x38(%rsi),%rcx"),
            (0xF99424, "testq", "%rcx,%rcx"),
            (0xF99429, "cmpq", "%rsi,%rcx"),
            (0xF9942C, "setne", "%dl"),
            (0xF9942F, "movq", "(%rcx),%rax"),
            (0xF99432, "movq", "0x20(%rax),%rax"),
            (0xF9943C, "movq", "$0x0,0x38(%rsi)"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, target in (
        ("enumerate_guard_relock", 0xF9AB2D, 0xF9AB56),
        ("enumerate_guard_relock", 0xF9AB33, 0xF9AB60),
        ("enumerate_guard_relock", 0xF9AB48, 0xF9AB74),
        ("eh_enumerate_callback_cleanup", 0xF9AAD7, 0xF9AAF4),
        ("eh_drain_callback_cleanup", 0xF99427, 0xF99444),
    ):
        branch(label, site, "je", target)
    branch("enumerate_guard_relock", 0xF9AB3F, "jne", 0xF9AB6A)
    branch("eh_drain_guard_unlock", 0xF993E0, "jne", 0xF993EB)
    cfg_call("eh_enumerate_callback_cleanup", 0xF9AAE6)
    cfg_call("eh_drain_callback_cleanup", 0xF99436)
    cfg_call("callback_vector_destroy", 0x1182F)

    for label, site, target, suffix in (
        ("continuation_base_construct", 0x4BB6AA, 0x7986B10, ",%rax"),
        ("continuation_base_construct", 0x4BB6B4, 0x7986B30, ",%rax"),
        ("async_join_callbacks", 0x4A685C, 0x7986BC0, ",%r8"),
        ("continuation_state", 0x4BAC75, 0x79890D0, ",%rcx"),
        ("final_dependency_bind", 0x6A7FB6, 0x7991920, ",%rax"),
        ("task_complete_candidate", 0xF6CBBC, 0x99C4F30, ",%rax"),
    ):
        rip(label, site, "leaq", target, suffix)
    for event, destination in ((4, 0x4BACAE), (6, 0x4BAD5F)):
        relative = struct.unpack("<i", pe.read(0x79890D0 + event * 4, 4))[0]
        require(0x79890D0 + relative == destination and destination in decoded["continuation_state"])
    for label, site, target in (("task_cancel_entry", 0x4BB97B, 0x4BABD0),
                                ("task_result_cancel_entry", 0x4BBE8F, 0x4BABD0),
                                ("final_dependency_ready_entry", 0x6A8F64, 0x6A8F80)):
        item = instruction(label, site, "jmp", f"{IMAGE_BASE + target:#x}")
        require(len(item.raw) == 5 and item.raw[0] == 0xE9 and
                site + 5 + struct.unpack("<i", item.raw[1:])[0] == target)
    for label, site, mnemonic, operands in (
        ("continuation_base_construct", 0x4BB6B1, "movq", "%rax,(%rdi)"),
        ("continuation_base_construct", 0x4BB6BB, "movq", "%rax,0x70(%rdi)"),
        ("async_join_callbacks", 0x4A6863, "movq", "%r8,0x140(%rbp)"),
        ("verdict_body_capture_copy", 0x23D140, "movq", "0x18(%rcx),%rax"),
        ("verdict_body_capture_copy", 0x23D144, "movq", "%rax,0x18(%rdx)"),
        ("verdict_body_capture_copy", 0x23D148, "movups", "0x8(%rcx),%xmm0"),
        ("verdict_body_capture_copy", 0x23D14C, "movups", "%xmm0,0x8(%rdx)"),
        ("verdict_body_capture_copy", 0x23D150, "retq", ""),
        ("continuation_run", 0x4BBAB7, "leaq", "0x70(%rsi),%r13"),
        ("continuation_run", 0x4BBABB, "leaq", "0xe8(%rsi),%r14"),
        ("continuation_run", 0x4BBAD8, "movl", "$0x6,%r12d"),
        ("continuation_run", 0x4BBB15, "movq", "%r13,-0x28(%rbp)"),
        ("continuation_run", 0x4BBB19, "movq", "%r14,%rcx"),
        ("continuation_run", 0x4BBB1C, "leaq", "-0x28(%rbp),%rdx"),
        ("continuation_run", 0x4BBBCD, "movq", "%rsi,%rcx"),
        ("continuation_run", 0x4BBBD0, "movl", "%r12d,%edx"),
        ("continuation_run", 0x4BBBD3, "xorl", "%r8d,%r8d"),
        ("continuation_run", 0x4BBBD6, "xorl", "%r9d,%r9d"),
        ("task_execution", 0x4BC4BA, "movq", "%rcx,%rsi"),
        ("task_execution", 0x4BC4BD, "movq", "(%rdx),%rax"),
        ("task_execution", 0x4BC4C4, "leaq", "0x18(%rax),%rdi"),
        ("task_execution", 0x4BC4FB, "movq", "%rdi,%rcx"),
        ("task_execution", 0x4BC5B2, "movb", "$0x1,0x38(%rsi)"),
        ("task_body_dispatch", 0x4BC5FC, "movq", "%rcx,%rdx"),
        ("task_body_dispatch", 0x4BC5FF, "movq", "(%rcx),%rax"),
        ("task_body_dispatch", 0x4BC602, "movq", "0x10(%rax),%rax"),
        ("task_body_dispatch", 0x4BC606, "movq", "%rsi,%rcx"),
        ("task_status_value", 0x834370, "movl", "(%rcx),%eax"),
        ("task_status_value", 0x834372, "retq", ""),
        ("continuation_state", 0x4BABFA, "movb", "%r8b,%r14b"),
        ("continuation_state", 0x4BABFD, "movq", "%rcx,%rdi"),
        ("continuation_state", 0x4BAC00, "movl", "%edx,0x44(%rbp)"),
        ("continuation_state", 0x4BAC23, "leaq", "0x128(%rdi),%rsi"),
        ("continuation_state", 0x4BAC57, "leaq", "0x44(%rbp),%rcx"),
        ("continuation_state", 0x4BAC63, "cmpl", "$0x6,%eax"),
        ("continuation_state", 0x4BAC6C, "leaq", "0x178(%rdi),%rbx"),
        ("continuation_state", 0x4BAC7C, "movslq", "(%rcx,%rax,4),%rax"),
        ("continuation_state", 0x4BAC80, "addq", "%rcx,%rax"),
        ("continuation_state", 0x4BAC83, "jmpq", "*%rax"),
        ("continuation_state", 0x4BAD5F, "movq", "%rbx,%rcx"),
        ("continuation_state", 0x4BAD6A, "movl", "$0x6,%r12d"),
        ("continuation_state", 0x4BAD70, "cmpl", "$0x2,%eax"),
        ("continuation_state", 0x4BAD7D, "movl", "%r12d,0x178(%rdi)"),
        ("continuation_state", 0x4BAD84, "leaq", "0x180(%rdi),%rdx"),
        ("continuation_state", 0x4BAD8B, "movq", "%rbp,%rcx"),
        ("continuation_state", 0x4BAE84, "cmpl", "$0x3,%eax"),
        ("continuation_state", 0x4BAE91, "xorl", "%esi,%esi"),
        ("continuation_state", 0x4BAE93, "xorl", "%r15d,%r15d"),
        ("continuation_state", 0x4BAF85, "leaq", "0x88(%rdi),%rbx"),
        ("continuation_state", 0x4BAFD2, "movq", "%rax,(%rbx)"),
        ("continuation_state", 0x4BAFD5, "leaq", "0x70(%rdi),%rbx"),
        ("continuation_state", 0x4BAFE2, "movq", "(%rbp),%r15"),
        ("continuation_state", 0x4BAFE6, "movq", "0x8(%rbp),%r12"),
        ("continuation_state", 0x4BB00C, "movq", "0x40(%r15),%rcx"),
        ("continuation_state", 0x4BB01C, "movq", "0x10(%rax),%rax"),
        ("continuation_state", 0x4BB020, "movq", "%rbx,%rdx"),
        ("continuation_state", 0x4BB031, "addq", "$0x48,%r15"),
        ("continuation_vector_transfer", 0xDAE7, "movq", "%rax,(%rsi)"),
        ("continuation_vector_transfer", 0xDAEE, "movq", "%rax,0x8(%rsi)"),
        ("continuation_vector_transfer", 0xDAF6, "movq", "%rax,0x10(%rsi)"),
        ("continuation_vector_transfer", 0xDAFD, "movups", "%xmm0,(%rdi)"),
        ("continuation_vector_transfer", 0xDB00, "movq", "$0x0,0x10(%rdi)"),
        ("task_cancel_entry", 0x4BB970, "movl", "$0x4,%edx"),
        ("task_cancel_entry", 0x4BB975, "movb", "$0x1,%r8b"),
        ("task_cancel_entry", 0x4BB978, "xorl", "%r9d,%r9d"),
        ("task_result_cancel_entry", 0x4BBE80, "addq", "$-0x70,%rcx"),
        ("task_result_cancel_entry", 0x4BBE84, "movl", "$0x4,%edx"),
        ("task_result_cancel_entry", 0x4BBE89, "movb", "$0x1,%r8b"),
        ("task_result_cancel_entry", 0x4BBE8C, "xorl", "%r9d,%r9d"),
        ("continuation_state", 0x4BACBF, "cmpl", "$0x1,%eax"),
        ("continuation_state", 0x4BACD0, "cmpl", "$0x2,%eax"),
        ("continuation_state", 0x4BACD9, "testb", "%r14b,%r14b"),
        ("continuation_state", 0x4BB216, "movl", "$0x3,(%rbx)"),
        ("continuation_state", 0x4BB21F, "xorl", "%r15d,%r15d"),
        ("task_status_complete", 0xF6CC20, "cmpl", "$0x4,(%rcx)"),
        ("task_status_complete", 0xF6CC23, "setae", "%al"),
        ("task_status_complete", 0xF6CC26, "retq", ""),
        ("task_result_register", 0x4BBF0C, "addq", "$0xb8,%rcx"),
        ("task_result_register", 0x4BBF38, "leaq", "0x108(%rsi),%rcx"),
        ("task_result_register", 0x4BBF44, "testb", "%al,%al"),
        ("task_result_register", 0x4BBF65, "movq", "0x10(%rax),%rax"),
        ("task_result_register", 0x4BBF69, "movq", "%rsi,%rdx"),
        ("task_result_register", 0x4BC076, "movq", "0x118(%rsi),%rdx"),
        ("task_result_register", 0x4BC0A8, "addq", "$0x110,%rsi"),
        ("task_result_register", 0x4BC114, "addq", "$0x48,0x118(%rsi)"),
        ("current_task_scope_enter", 0xF6C6E7, "movq", "%rdx,%rdi"),
        ("current_task_scope_enter", 0xF6C721, "leaq", "0xc58(%rax),%rbx"),
        ("current_task_scope_enter", 0xF6C728, "movq", "0xc58(%rax),%rcx"),
        ("current_task_scope_enter", 0xF6C72F, "movq", "%rcx,(%rsi)"),
        ("current_task_scope_enter", 0xF6C740, "movq", "%rdi,(%rbx)"),
        ("current_task_scope_restore", 0xF6C755, "movq", "(%rcx),%rsi"),
        ("current_task_scope_restore", 0xF6C78C, "movq", "%rsi,0xc58(%rax)"),
        ("task_complete_candidate", 0xF6CBA8, "movq", "0x10(%rcx),%rcx"),
        ("task_complete_candidate", 0xF6CBAF, "movq", "0x38(%rax),%rax"),
        ("task_complete_candidate", 0xF6CBC3, "movq", "%rax,0x10(%rsi)"),
        ("final_dependency_bind", 0x6A7EE9, "movq", "%rcx,0x188(%rsi)"),
        ("final_dependency_bind", 0x6A7EF7, "movq", "%rax,0x190(%rsi)"),
        ("final_dependency_bind", 0x6A7FBD, "movq", "%rax,-0x50(%rbp)"),
        ("final_dependency_bind", 0x6A7FC1, "movq", "%rdi,-0x48(%rbp)"),
        ("final_dependency_bind", 0x6A7FC5, "movq", "%rsi,-0x40(%rbp)"),
        ("final_dependency_bind", 0x6A7FD4, "movq", "0x28(%rax),%rax"),
        ("final_dependency_ready_entry", 0x6A8F60, "addq", "$0x8,%rcx"),
        ("final_dependency_ready", 0x6A8F9E, "movq", "0x8(%rcx),%rdx"),
        ("final_dependency_ready", 0x6A8FB0, "testl", "%eax,%eax"),
        ("final_dependency_ready", 0x6A8FB4, "leal", "0x1(%rax),%r8d"),
        ("final_dependency_ready", 0x6A8FB9, "cmpxchgl", "%r8d,0x8(%rdx)"),
        ("final_dependency_ready", 0x6A8FF6, "cmpl", "$0x1,%eax"),
        ("final_dependency_ready", 0x6A9019, "movl", "$0x1,%edx"),
        ("final_dependency_ready", 0x6A9029, "testb", "%al,%al"),
        ("final_dependency_ready", 0x6A9086, "movq", "0x20(%rcx),%r9"),
        ("final_dependency_ready", 0x6A9091, "xorl", "%r8d,%r8d"),
        ("verdict_context_cleanup", 0x6A9206, "movq", "0x8(%rcx),%rsi"),
        ("verdict_context_cleanup", 0x6A922B, "movq", "0xc0(%rsi),%rdi"),
        ("verdict_task_body", 0x4BCA8E, "movq", "0x8(%rdx),%rbx"),
        ("verdict_task_body", 0x4BCC0D, "movl", "0x48(%rbx),%r9d"),
    ):
        instruction(label, site, mnemonic, operands)
    # This non-owner guard belongs to a global service; the manager alias still comes from the raw capture.
    for label, sites in (
        ("verdict_task_body", (
            (0x4BCA69, "movq", "%rdx,%rsi"),
            (0x4BCA6C, "movq", "%rcx,%r15"),
            (0x4BCAA4, "movq", "%rbx,%rcx"),
            (0x4BCAA7, "movq", "%r15,%rdx"),
            (0x4BCAC5, "testq", "%rax,%rax"),
            (0x4BCACA, "cmpb", "$0x1,(%rax)"),
            (0x4BCAD6, "testq", "%rcx,%rcx"),
            (0x4BCAD9, "movq", "%r15,-0x8(%rbp)"),
            (0x4BCBD7, "xorl", "%edi,%edi"),
            (0x4BCBE8, "movq", "%rax,-0x38(%rbp)"),
            (0x4BCBEC, "movq", "%rdi,-0x30(%rbp)"),
            (0x4BCBF0, "movq", "%rcx,-0x28(%rbp)"),
            (0x4BCBF4, "testq", "%rax,%rax"),
            (0x4BCBF9, "cmpb", "$0x1,(%rax)"),
            (0x4BCBFE, "movq", "(%rcx),%rax"),
            (0x4BCC01, "movq", "0x118(%rax),%rax"),
            (0x4BCC08, "movzbl", "0x18(%rsi),%r8d"),
            (0x4BCC11, "movq", "-0x8(%rbp),%rdx"),
        )),
        ("verdict_completion_candidate", (
            (0x4A747A, "movq", "%rcx,%rdi"),
            (0x4A7529, "movq", "%rdi,%r8"),
            (0x4A756A, "movq", "%r8,%rdi"),
            (0x4A757B, "movq", "%r8,%rdi"),
            (0x4A767C, "movq", "0xc0(%rbp),%r15"),
            (0x4A768E, "movq", "(%r15),%r12"),
            (0x4A7691, "movq", "0x8(%r15),%rsi"),
            (0x4A77E1, "movq", "(%r12),%rcx"),
            (0x4A77E5, "movq", "(%rcx),%rax"),
            (0x4A77E8, "movq", "0x8(%rax),%rax"),
            (0x4A77F2, "cmpl", "$0x1,%eax"),
            (0x4A7820, "movq", "(%r12),%rcx"),
            (0x4A7824, "movq", "(%rcx),%rax"),
            (0x4A7827, "movq", "0x20(%rax),%rax"),
            (0x4A78EF, "movzbl", "0xc0(%rdi),%ecx"),
            (0x4A7915, "movzbl", "0xc0(%rdi),%ecx"),
            (0x4A797E, "movzbl", "0x90(%rdi),%eax"),
            (0x4A798B, "addq", "$0x98,%rdi"),
            (0x4A79CE, "movq", "0x48(%rdi),%r15"),
            (0x4A79EA, "movq", "(%r13),%rax"),
            (0x4A79EE, "movq", "0x118(%rax),%rax"),
            (0x4A79F9, "movq", "%r13,%rcx"),
            (0x4A79FF, "movl", "%r15d,%r9d"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for site, target, suffix in (
        (0x4BCABE, 0x9AE1F10, ",%rax"), (0x4BCACF, 0x9AE1F18, ",%rcx"),
        (0x4BCAE7, 0x9AE1F10, ",%rax"), (0x4BCAEE, 0x9AE1F18, ",%rdi"),
        (0x4BCBD9, 0x9AE1F20, ",%rcx"),
    ):
        rip("verdict_task_body", site, "movq", target, suffix)
    rip("verdict_completion_candidate", 0x4A79A1, "movq", 0x9AE1F20, ",%r13")
    for label, site, mnemonic, target in (
        ("verdict_task_body", 0x4BCAC8, "je", 0x4BCAFA),
        ("verdict_task_body", 0x4BCACD, "jne", 0x4BCAFA),
        ("verdict_task_body", 0x4BCADD, "je", 0x4BCBD7),
        ("verdict_task_body", 0x4BCAF5, "jmp", 0x4BCBD9),
        ("verdict_task_body", 0x4BCBF7, "je", 0x4BCC1B),
        ("verdict_task_body", 0x4BCBFC, "jne", 0x4BCC1B),
        ("verdict_completion_candidate", 0x4A77F5, "je", 0x4A7820),
        ("verdict_completion_candidate", 0x4A77DB, "je", 0x4A78C3),
        ("verdict_completion_candidate", 0x4A78CE, "je", 0x4A7915),
        ("verdict_completion_candidate", 0x4A78E4, "je", 0x4A792D),
        ("verdict_completion_candidate", 0x4A78ED, "jne", 0x4A78E0),
        ("verdict_completion_candidate", 0x4A7A60, "je", 0x4A7627),
        ("verdict_completion_candidate", 0x4A7ADB, "jmp", 0x4A7627),
    ):
        branch(label, site, mnemonic, target)
    atomic_count("verdict_task_body", 0x4BCAE3, "incl", "0x8(%rcx)")
    for label, site in (("verdict_task_body", 0x4BCC15), ("verdict_completion_candidate", 0x4A77EC),
                        ("verdict_completion_candidate", 0x4A782E), ("verdict_completion_candidate", 0x4A7A02)):
        cfg_call(label, site)
    for label, site, mnemonic, target in (
        ("continuation_run", 0x4BBB51, "je", 0x4BBBCD),
        ("continuation_state", 0x4BAC66, "ja", 0x4BAEEF),
        ("continuation_state", 0x4BAD73, "jne", 0x4BAE7C),
        ("continuation_state", 0x4BAE8B, "je", 0x4BAD7D),
        ("continuation_state", 0x4BACC2, "je", 0x4BAD79),
        ("continuation_state", 0x4BACD3, "jne", 0x4BAE98),
        ("continuation_state", 0x4BACE0, "je", 0x4BAD7D),
        ("continuation_state", 0x4BACE6, "jmp", 0x4BB216),
        ("continuation_state", 0x4BB222, "jmp", 0x4BAEF6),
        ("continuation_state", 0x4BAF66, "je", 0x4BB086),
        ("continuation_state", 0x4BB038, "jne", 0x4BB000),
        ("task_result_register", 0x4BBF46, "je", 0x4BBFA6),
        ("final_dependency_ready", 0x6A8FA5, "je", 0x6A909D),
        ("final_dependency_ready", 0x6A8FB2, "je", 0x6A8FD4),
        ("final_dependency_ready", 0x6A8FBE, "jne", 0x6A8FB0),
        ("final_dependency_ready", 0x6A8FF9, "jne", 0x6A9064),
        ("final_dependency_ready", 0x6A902B, "je", 0x6A909D),
    ):
        branch(label, site, mnemonic, target)
    for label, site in (("task_body_dispatch", 0x4BC60D), ("continuation_state", 0x4BAFAB),
                        ("continuation_state", 0x4BB023), ("task_result_register", 0x4BBF6C),
                        ("task_complete_candidate", 0xF6CBB6), ("final_dependency_bind", 0x6A7FD8),
                        ("final_dependency_ready", 0x6A9097)):
        cfg_call(label, site)
    atomic_count("final_dependency_bind", 0x6A7F7D, "incl", "0xc(%rsi)")
    require(instruction("final_dependency_ready", 0x6A8FB8, "lock", "").raw == b"\xf0")
    atomic_count("verdict_context_cleanup", 0x6A9237, "decl", "0x8(%rdi)")
    atomic_count("verdict_context_cleanup", 0x6A924C, "decl", "0xc(%rdi)")
    no_handler_labels = ("task_execution", "worker_process")
    for label in no_handler_labels:
        header = pe.read(FUNCTIONS[label][2], 4)
        require(header[0] & 7 == 1 and header[0] >> 3 == 0)
    for label, site, mnemonic, operands in (
        ("task_executor", 0xF6ED3D, "movdqu", "%xmm0,0x118(%rsi)"),
        ("task_executor", 0xF6EDAB, "movq", "0xd0(%rbp),%r14"),
        ("task_executor", 0xF6EDCA, "movq", "(%r14),%rax"),
        ("task_executor", 0xF6EDCD, "movq", "0x18(%rax),%rax"),
        ("task_executor", 0xF6EDD1, "movq", "%r14,%rcx"),
        ("task_executor", 0xF6EDD4, "movq", "%rsi,%rdx"),
        ("task_executor", 0xF6EDDD, "movl", "%eax,%ebx"),
        ("task_executor", 0xF6EE74, "movq", "0x120(%rsi),%rdi"),
        ("task_executor", 0xF6EE7B, "movdqu", "%xmm0,0x118(%rsi)"),
        ("eh_executor_run_terminate", 0xF6EF1D, "int3", ""),
        ("eh_run_mutex_unlock", 0x4BBCA9, "movq", "-0x10(%rbp),%rcx"),
        ("eh_run_tls_restore", 0x4BBC69, "leaq", "-0x18(%rbp),%rcx"),
        ("eh_run_scope_cleanup", 0x4BBC29, "leaq", "-0x1(%rbp),%rcx"),
        ("empty_scope_cleanup", 0xB520, "retq", ""),
        ("eh_dispatch_vector_cleanup", 0x4BC705, "movq", "-0x8(%rbp),%rcx"),
        ("shared_pair_vector_cleanup", 0x51310, "addq", "$0x10,%rdi"),
        ("shared_pair_vector_cleanup", 0x51319, "movq", "0x8(%rdi),%rbx"),
        ("shared_pair_vector_cleanup", 0x51385, "movups", "%xmm0,(%rsi)"),
        ("shared_pair_vector_cleanup", 0x51388, "movq", "$0x0,0x10(%rsi)"),
    ):
        instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, operands in (
        ("task_executor", 0xF6ED2A, "incl", "0x8(%rax)"),
        ("task_executor", 0xF6EE88, "decl", "0x8(%rdi)"),
        ("task_executor", 0xF6EE9D, "decl", "0xc(%rdi)"),
        ("shared_pair_vector_cleanup", 0x51322, "decl", "0x8(%rbx)"),
        ("shared_pair_vector_cleanup", 0x51337, "decl", "0xc(%rbx)"),
    ):
        atomic_count(label, site, mnemonic, operands)
    for label, site in (("task_executor", 0xF6EDD7), ("task_executor", 0xF6EE97),
                        ("task_executor", 0xF6EEAD), ("shared_pair_vector_cleanup", 0x51331),
                        ("shared_pair_vector_cleanup", 0x51347)):
        cfg_call(label, site)
    # Extra processor entries do not by themselves prove another thread can consume the Login pool.
    for label, sites in (
        ("worker_sync_consumer", (
            (0xF6E7A6, "cmpl", "$0x0,0x60(%rcx)"),
            (0xF6E7AC, "addq", "$0x28,%rsp"),
            (0xF6E7B0, "popq", "%rdi"),
            (0xF6E7B1, "popq", "%rsi"),
            (0xF6E7B7, "movq", "%rdx,%rsi"),
            (0xF6E7BA, "movq", "%rcx,%rdi"),
            (0xF6E7C2, "movq", "%rdi,%rcx"),
            (0xF6E7C5, "movq", "%rsi,%rdx"),
            (0xF6E7C8, "movl", "%eax,0x60(%rdi)"),
            (0xF6E7D1, "movq", "%gs:0x58,%r8"),
            (0xF6E7DA, "movq", "(%r8,%rax,8),%rax"),
            (0xF6E7DE, "movq", "%rdi,0xc60(%rax)"),
        )),
        ("worker_start_candidate", (
            (0xF6E274, "movq", "%rcx,%rsi"),
            (0xF6E290, "movq", "%rax,%rdi"),
            (0xF6E293, "movq", "%rsi,(%rax)"),
            (0xF6E2B2, "movq", "%rdi,%r9"),
        )),
        ("worker_thread_entry", (
            (0xF71458, "movq", "(%rcx),%rdi"),
            (0xF7149E, "cmpl", "$0x0,0x60(%rdi)"),
            (0xF714A9, "movl", "%eax,0x60(%rdi)"),
            (0xF714B2, "movq", "%gs:0x58,%rcx"),
            (0xF714BB, "movq", "(%rcx,%rax,8),%rax"),
            (0xF714BF, "movq", "%rdi,0xc60(%rax)"),
            (0xF714C6, "movl", "$0x2,%eax"),
            (0xF714CB, "xchgl", "%eax,0x64(%rdi)"),
            (0xF714CE, "movq", "0x128(%rdi),%rax"),
            (0xF714D5, "movq", "%rax,-0x18(%rbp)"),
            (0xF714D9, "movq", "(%rdi),%rax"),
            (0xF714DC, "movq", "0x8(%rax),%rax"),
            (0xF714E0, "movq", "%rdi,%rcx"),
            (0xF714E9, "xorb", "$0x1,%al"),
            (0xF714EB, "movb", "%al,-0x10(%rbp)"),
            (0xF714EE, "leaq", "-0x18(%rbp),%rbx"),
            (0xF71508, "movl", "0x64(%rdi),%eax"),
            (0xF7150B, "cmpl", "$0x2,%eax"),
            (0xF71510, "movq", "%rdi,%rcx"),
            (0xF71513, "movq", "%rbx,%rdx"),
            (0xF7152F, "movq", "%gs:0x58,%rcx"),
            (0xF71538, "movq", "(%rcx,%rax,8),%rax"),
            (0xF7153C, "movq", "$0x0,0xc60(%rax)"),
        )),
        ("worker_tls_local", (
            (0xF6EC66, "movq", "%gs:0x58,%rcx"),
            (0xF6EC6F, "movq", "(%rcx,%rax,8),%rax"),
            (0xF6EC73, "movq", "0xc60(%rax),%rax"),
            (0xF6EC7A, "retq", ""),
        )),
        ("group_wait_candidate", (
            (0xF9AC9D, "movq", "%rcx,%rdi"),
            (0xF9AD3B, "movq", "0x18(%rdi),%rax"),
            (0xF9AD3F, "movl", "0x60(%rax),%ebx"),
            (0xF9AD47, "cmpl", "%eax,%ebx"),
            (0xF9AD64, "testq", "%rax,%rax"),
            (0xF9AD69, "movq", "%rax,(%rbp)"),
            (0xF9AD6D, "movb", "$0x1,0x20(%rbp)"),
            (0xF9AD71, "movb", "$0x1,%al"),
            (0xF9AD8B, "movzbl", "0x20(%rbp),%eax"),
            (0xF9ADFE, "movzbl", "%al,%eax"),
            (0xF9AE01, "cmpl", "$0x1,%eax"),
            (0xF9AE0E, "testl", "%eax,%eax"),
            (0xF9B37C, "leaq", "-0x50(%rbp),%rsi"),
            (0xF9B390, "testl", "%eax,%eax"),
            (0xF9B39B, "testq", "%rcx,%rcx"),
            (0xF9B3A4, "cmpl", "$0x0,0x8(%rcx)"),
            (0xF9B3AA, "movq", "(%rbp),%rdi"),
            (0xF9B3AE, "movq", "%rdi,%rcx"),
            (0xF9B3B1, "movq", "%rsi,%rdx"),
            (0xF9B3B9, "movq", "%rdi,%rcx"),
            (0xF9B3BC, "movq", "%rsi,%rdx"),
        )),
        ("worker_run_options", (
            (0xF6EC35, "movq", "%rdx,%rsi"),
            (0xF6EC38, "movq", "0x128(%rcx),%rax"),
            (0xF6EC3F, "movq", "%rax,(%rdx)"),
            (0xF6EC42, "movq", "(%rcx),%rax"),
            (0xF6EC45, "movq", "0x8(%rax),%rax"),
            (0xF6EC4F, "xorb", "$0x1,%al"),
            (0xF6EC51, "movb", "%al,0x8(%rsi)"),
        )),
        ("worker_process", (
            (0xF6E7F9, "movq", "%rdx,%rbx"),
            (0xF6E7FC, "movq", "%rcx,%rsi"),
            (0xF6E8D4, "movq", "%rsi,%rcx"),
            (0xF6E8D7, "movq", "%rbx,%rdx"),
        )),
        ("task_executor", (
            (0xF6ECA2, "movq", "%rdx,%rdi"),
            (0xF6ECA5, "movq", "%rcx,%rsi"),
            (0xF6ECBB, "movq", "(%rdi),%r8"),
            (0xF6ECBE, "leaq", "0xd0(%rbp),%rdx"),
            (0xF6ECC5, "movq", "%rsi,%rcx"),
        )),
        ("worker_try_pop", (
            (0xF6EAD9, "movq", "%r8,%rbx"),
            (0xF6EAE2, "leaq", "0x138(%rcx),%rdi"),
            (0xF6EB40, "leaq", "-0x10(%rbp),%rdx"),
            (0xF6EB44, "movq", "%rbx,%rcx"),
            (0xF6EB47, "movl", "%r15d,%r8d"),
            (0xF6EB4F, "movq", "-0x10(%rbp),%rax"),
            (0xF6EB53, "testq", "%rax,%rax"),
            (0xF6EB73, "movq", "%rdi,%rcx"),
            (0xF6EB79, "movl", "$0x7fffffff,%r8d"),
        )),
        ("pool_try_pop", (
            (0xF9D994, "movq", "%rcx,%rdi"),
            (0xF9D99D, "leaq", "0x138(%rcx),%rbx"),
            (0xF9D9D1, "movq", "%rdi,%rcx"),
            (0xF9D9DC, "movq", "%rbx,%rcx"),
        )),
        ("coroutine_pool_constructor_candidate", (
            (0xF9D0C9, "movb", "$0x0,0x18(%r12)"),
        )),
        ("pool_queue", (
            (0xF9C150, "movq", "%rcx,%rsi"),
            (0xF9C153, "movq", "%rdx,-0x8(%rbp)"),
            (0xF9C228, "testb", "%al,%al"),
            (0xF9C22C, "cmpb", "$0x0,0x18(%rsi)"),
            (0xF9C232, "movq", "-0x8(%rbp),%rax"),
            (0xF9C236, "movq", "(%rax),%rcx"),
            (0xF9C23E, "testb", "%al,%al"),
            (0xF9C3D3, "movq", "0x28(%rsi),%rax"),
            (0xF9C3D7, "movq", "-0x8(%rax),%rcx"),
            (0xF9C3DB, "movq", "-0x8(%rbp),%rax"),
            (0xF9C3DF, "movupd", "(%rax),%xmm0"),
            (0xF9C3E3, "movapd", "%xmm0,-0x50(%rbp)"),
            (0xF9C3E8, "xorpd", "%xmm0,%xmm0"),
            (0xF9C3EC, "movupd", "%xmm0,(%rax)"),
            (0xF9C3F0, "leaq", "-0x50(%rbp),%rdx"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("worker_sync_consumer", 0xF6E7AA, "je", 0xF6E7B7),
        ("worker_thread_entry", 0xF714A2, "jne", 0xF714C6),
        ("worker_thread_entry", 0xF714F2, "jmp", 0xF71508),
        ("worker_thread_entry", 0xF7150E, "jne", 0xF71529),
        ("worker_thread_entry", 0xF71527, "jmp", 0xF71508),
        ("group_wait_candidate", 0xF9AD49, "jne", 0xF9AD5F),
        ("group_wait_candidate", 0xF9AD67, "je", 0xF9AD91),
        ("group_wait_candidate", 0xF9AE08, "jg", 0xF9AEC0),
        ("group_wait_candidate", 0xF9AE10, "jne", 0xF9AF7A),
        ("group_wait_candidate", 0xF9B392, "jne", 0xF9B3CB),
        ("group_wait_candidate", 0xF9B39E, "je", 0xF9B4C3),
        ("group_wait_candidate", 0xF9B3A8, "je", 0xF9B3DB),
        ("group_wait_candidate", 0xF9B3C9, "jmp", 0xF9B380),
        ("worker_try_pop", 0xF6EB56, "je", 0xF6EB73),
        ("pool_queue", 0xF9C22A, "je", 0xF9C2A3),
        ("pool_queue", 0xF9C230, "jne", 0xF9C246),
        ("pool_queue", 0xF9C240, "je", 0xF9C3D3),
    ):
        branch(label, site, mnemonic, target)
    for site in (0xF6E7B2, 0xF6E7EB):
        tail = instruction("worker_sync_consumer", site, "jmp", "0x140f6e7f0")
        require(tail.raw[0] == 0xE9 and len(tail.raw) == 5 and
                site + 5 + struct.unpack("<i", tail.raw[1:])[0] == FUNCTIONS["worker_process"][0])
    for label, site in (("worker_sync_consumer", 0xF6E7CB), ("worker_thread_entry", 0xF714AC),
                        ("worker_thread_entry", 0xF71529), ("worker_tls_local", 0xF6EC60)):
        rip(label, site, "movl", 0x9B57FB0, ",%eax")
    rip("worker_start_candidate", 0xF6E2A7, "leaq", 0xF71440, ",%r8")
    for label, site in (("worker_thread_entry", 0xF714E3), ("worker_run_options", 0xF6EC49)):
        cfg_call(label, site)
    # The initial worker reaches the nonthreaded start branch through the empty-vector insertion path.
    for label, sites in (
        ("instance_initialize", (
            (0x8A35C6, "movq", "%rcx,%rdi"),
            (0x8A3F62, "movq", "%rax,0x1740(%rbp)"),
            (0x8A3F69, "movq", "%rax,%rcx"),
            (0x8A3F6C, "movl", "$0x14,%r8d"),
            (0x8A3F7E, "movq", "0x1740(%rbp),%rax"),
            (0x8A3F85, "movq", "%rax,0xe0(%rdi)"),
        )),
        ("scheduler_constructor_candidate", (
            (0xF6F94D, "movq", "%rcx,%rbx"),
            (0xF6F9B4, "movq", "%rbx,-0x18(%rbp)"),
            (0xF6FAE8, "movq", "%rax,-0x20(%rbp)"),
            (0xF6FAEC, "movq", "%rax,%rcx"),
            (0xF6FAEF, "movq", "-0x18(%rbp),%r8"),
            (0xF6FAF8, "movq", "-0x18(%rbp),%rsi"),
            (0xF6FB00, "movq", "-0x20(%rbp),%rax"),
            (0xF6FB04, "movq", "%rax,0x50(%rsi)"),
            (0xF6FB23, "movl", "%eax,0x60(%rsi)"),
        )),
        ("coroutine_pool_constructor_candidate", (
            (0xF9D077, "movq", "%r8,%rsi"),
            (0xF9D07D, "movq", "%rcx,%r12"),
            (0xF9D0CF, "leaq", "0x20(%r12),%rax"),
            (0xF9D0D4, "movq", "%rax,0x10(%rbp)"),
            (0xF9D0D8, "xorps", "%xmm0,%xmm0"),
            (0xF9D0DB, "movups", "%xmm0,0x20(%r12)"),
            (0xF9D0E1, "movups", "%xmm0,0x30(%r12)"),
            (0xF9D0FD, "movq", "%r12,0x20(%rbp)"),
            (0xF9D1DF, "movq", "%rsi,0xa0(%r12)"),
            (0xF9D283, "movq", "0x20(%rbp),%rsi"),
            (0xF9D2AB, "movq", "%rsi,0x38(%rsp)"),
            (0xF9D2D2, "movq", "%rax,%rcx"),
            (0xF9D2D5, "movq", "%rax,0x8(%rbp)"),
            (0xF9D2DC, "xorl", "%r9d,%r9d"),
            (0xF9D2E4, "movq", "0x8(%rbp),%rax"),
            (0xF9D2E8, "movq", "%rax,0x18(%rbp)"),
            (0xF9D2EC, "movq", "0x28(%rsi),%rdx"),
            (0xF9D2F0, "cmpq", "0x30(%rsi),%rdx"),
            (0xF9D300, "leaq", "0x18(%rbp),%r8"),
            (0xF9D304, "movq", "0x10(%rbp),%rcx"),
            (0xF9D30D, "movq", "0x18(%rbp),%rcx"),
            (0xF9D311, "testq", "%rcx,%rcx"),
            (0xF9D314, "movq", "0x20(%rbp),%rsi"),
            (0xF9D32B, "movq", "0x20(%rsi),%rax"),
            (0xF9D32F, "movq", "0x28(%rsi),%rcx"),
            (0xF9D333, "movq", "(%rax),%rax"),
            (0xF9D336, "movq", "%rax,0x58(%rsi)"),
            (0xF9D33A, "movq", "-0x8(%rcx),%rcx"),
        )),
        ("worker_vector_insert", (
            (0x21E190, "movq", "%rcx,%rsi"),
            (0x21E193, "movq", "(%rcx),%rbp"),
            (0x21E196, "movq", "0x8(%rcx),%r12"),
            (0x21E19A, "subq", "%rbp,%r12"),
            (0x21E19D, "sarq", "$0x3,%r12"),
            (0x21E1A1, "incq", "%r12"),
            (0x21E1E3, "movq", "%r8,%r15"),
            (0x21E1E6, "movq", "%rdx,%r14"),
            (0x21E232, "movq", "%rax,%rdi"),
            (0x21E235, "movq", "%r14,%rax"),
            (0x21E238, "subq", "%rbp,%rax"),
            (0x21E23F, "movq", "(%r15),%rcx"),
            (0x21E242, "movq", "$0x0,(%r15)"),
            (0x21E249, "movq", "%rcx,(%rdi,%rax)"),
            (0x21E24D, "movq", "(%rsi),%r15"),
            (0x21E250, "movq", "0x8(%rsi),%rcx"),
            (0x21E254, "cmpq", "%rcx,%r14"),
            (0x21E34C, "cmpq", "%r14,%r15"),
            (0x21E3BD, "testq", "%r15,%r15"),
            (0x21E43B, "movq", "%rdi,(%rsi)"),
            (0x21E43E, "leaq", "(%rdi,%r12,8),%rax"),
            (0x21E442, "movq", "%rax,0x8(%rsi)"),
        )),
        ("worker_constructor_candidate", (
            (0xF6DC8B, "subq", "$0x30,%rsp"),
            (0xF6DC97, "movq", "%rcx,%rsi"),
            (0xF6DCBC, "movb", "%r9b,0x8(%rsi)"),
            (0xF6DCEA, "movq", "0xa8(%rsp),%r12"),
            (0xF6DD7F, "movq", "$0x0,0x50(%rsi)"),
            (0xF6DD87, "movl", "$0x0,0x58(%rsi)"),
            (0xF6DD8E, "movabsq", "$0x100000000,%rax"),
            (0xF6DD98, "movq", "%rax,0x60(%rsi)"),
            (0xF6DE1F, "movq", "%r12,0x128(%rsi)"),
        )),
        ("worker_start_candidate", (
            (0xF6E274, "movq", "%rcx,%rsi"),
            (0xF6E277, "cmpb", "$0x1,0x8(%rcx)"),
            (0xF6E340, "movl", "$0x2,%eax"),
            (0xF6E34C, "xchgl", "%eax,0x64(%rsi)"),
            (0xF6E34F, "addq", "$0x70,%rsp"),
            (0xF6E353, "popq", "%rdi"),
            (0xF6E354, "popq", "%rsi"),
            (0xF6E355, "popq", "%rbp"),
            (0xF6E356, "retq", ""),
        )),
        ("task_group_constructor_candidate", (
            (0xF98B49, "movups", "0x8(%r8),%xmm0"),
            (0xF98B52, "movups", "%xmm0,0x8(%rdi)"),
            (0xF98B9D, "movq", "%r8,0x18(%rdi)"),
        )),
        ("group_process_candidate", (
            (0xF9BCC5, "movq", "%rcx,%rsi"),
            (0xF9BD4E, "movq", "0x18(%rsi),%rcx"),
            (0xF9BD52, "xorl", "%edx,%edx"),
            (0xF9BD54, "xorl", "%r8d,%r8d"),
            (0xF9BD57, "movl", "$0x1,%r9d"),
        )),
        ("scheduler_owner_gate", (
            (0xF70229, "movq", "%rcx,%rsi"),
            (0xF7033F, "movq", "%rsi,%rcx"),
        )),
        ("scheduler_coroutine_consumer", (
            (0xF6FD56, "movq", "%rcx,%rsi"),
            (0xF6FE7C, "movq", "%gs:0x58,%rdx"),
            (0xF6FE85, "movq", "(%rdx,%rcx,8),%rcx"),
            (0xF6FE89, "leaq", "0xc60(%rcx),%rcx"),
            (0xF6FE90, "movq", "%rcx,-0x18(%rbp)"),
            (0xF6FFB0, "movq", "0x50(%rsi),%rax"),
            (0xF6FFB4, "movq", "0x20(%rax),%rax"),
            (0xF6FFB8, "movq", "(%rax),%r12"),
            (0xF6FFBB, "movq", "0x128(%r12),%rax"),
            (0xF6FFDD, "cmpl", "$0x0,0x60(%r12)"),
            (0xF6FFEA, "movl", "%eax,0x60(%r12)"),
            (0xF6FFEF, "movq", "-0x18(%rbp),%rax"),
            (0xF6FFF3, "movq", "%r12,(%rax)"),
            (0xF6FFF6, "movq", "%r12,%rcx"),
        )),
        ("scheduler_rebind_owner", (
            (0xF707A0, "cmpl", "%edx,0x60(%rcx)"),
            (0xF707A5, "movl", "%edx,0x60(%rcx)"),
            (0xF707A8, "movq", "0x50(%rcx),%rax"),
            (0xF707AC, "movq", "0x20(%rax),%rax"),
            (0xF707B0, "movq", "(%rax),%rax"),
            (0xF707B3, "movl", "$0x0,0x60(%rax)"),
            (0xF707BA, "retq", ""),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("coroutine_pool_constructor_candidate", 0xF9D2F4, "je", 0xF9D300),
        ("coroutine_pool_constructor_candidate", 0xF9D318, "je", 0xF9D32B),
        ("worker_vector_insert", 0x21E257, "je", 0x21E34C),
        ("worker_vector_insert", 0x21E34F, "je", 0x21E3BD),
        ("worker_vector_insert", 0x21E3C0, "je", 0x21E43B),
        ("worker_start_candidate", 0xF6E27B, "jne", 0xF6E340),
        ("worker_start_candidate", 0xF6E345, "jmp", 0xF6E34C),
        ("scheduler_coroutine_consumer", 0xF6FFE3, "jne", 0xF6FFF6),
        ("scheduler_rebind_owner", 0xF707A3, "je", 0xF707BA),
    ):
        branch(label, site, mnemonic, target)
    tail = instruction("group_process_candidate", 0xF9BD62, "jmp", "0x140f70210")
    require(tail.raw[0] == 0xE9 and len(tail.raw) == 5 and
            0xF9BD67 + struct.unpack("<i", tail.raw[1:])[0] == 0xF70210)
    thread_creation_sites = (("worker_start_candidate", 0xF6E2B5),
                             ("instance_thread_start_candidate", 0x8AEBE4),
                             ("instance_teardown_candidate", 0x8AD40C))
    require(pe.import_at(0x80D8298) == (b"api-ms-win-crt-runtime-l1-1-0.dll", b"_beginthreadex"))
    for label, site in thread_creation_sites:
        item = instruction(label, site, "callq")
        require(re.fullmatch(r"\*-?0x[0-9a-f]+\(%rip\)", item.operands))
        require(site + len(item.raw) + struct.unpack("<i", item.raw[-4:])[0] == 0x80D8298)
    rip("instance_thread_start_candidate", 0x8AEBD6, "leaq", 0x8C34E0, ",%r8")
    rip("instance_teardown_candidate", 0x8AD3FE, "leaq", 0x8C3320, ",%r8")
    # Restoration sources differ: the main entry saves its creator ID; teardown saves the scheduler's prior ID.
    for label, sites in (
        ("instance_thread_start_candidate", (
            (0x8AEB9B, "movq", "%rcx,%rsi"),
            (0x8AEBAB, "movl", "%eax,%edi"),
            (0x8AEBBC, "movq", "%rax,%rbx"),
            (0x8AEBBF, "movq", "%rsi,(%rax)"),
            (0x8AEBC2, "movl", "%edi,0x8(%rax)"),
            (0x8AEBC5, "leaq", "0x10(%rbp),%rax"),
            (0x8AEBC9, "movq", "%rax,0x28(%rsp)"),
            (0x8AEBCE, "movl", "$0x0,0x20(%rsp)"),
            (0x8AEBE1, "movq", "%rbx,%r9"),
            (0x8AEBEA, "movq", "%rax,0x8(%rbp)"),
            (0x8AEBEE, "testq", "%rax,%rax"),
            (0x8AEBFC, "movups", "0x8(%rbp),%xmm0"),
            (0x8AEC04, "movups", "%xmm0,0x178(%rsi)"),
        )),
        ("instance_thread_entry", (
            (0x8C3507, "movq", "(%rcx),%rdi"),
            (0x8C350E, "movl", "0x8(%rcx),%esi"),
            (0x8C35AE, "movl", "%esi,0xc(%rbp)"),
            (0x8C35BA, "movq", "0xe0(%rdi),%rsi"),
            (0x8C35C6, "movq", "%rsi,%rcx"),
            (0x8C35C9, "movl", "%eax,%edx"),
            (0x8C40C3, "movq", "0xb8(%rdi),%rcx"),
            (0x8C40CA, "movq", "$0x0,0xb8(%rdi)"),
            (0x8C40D5, "testq", "%rcx,%rcx"),
            (0x8C40DA, "movq", "(%rcx),%rax"),
            (0x8C40DD, "movq", "(%rax),%rax"),
            (0x8C40E0, "movl", "$0x1,%edx"),
            (0x8C40F3, "movq", "0xe0(%rdi),%rcx"),
            (0x8C40FA, "movl", "0xc(%rbp),%edx"),
            (0x8C4102, "movb", "$0x1,%al"),
            (0x8C4104, "xchgb", "%al,0x100(%rdi)"),
        )),
        ("instance_teardown_candidate", (
            (0x8AD19F, "movl", "0x180(%rsi),%edi"),
            (0x8AD1A5, "testl", "%edi,%edi"),
            (0x8AD1B2, "cmpl", "%eax,%edi"),
            (0x8AD1BA, "leaq", "0x178(%rsi),%rax"),
            (0x8AD1C1, "movups", "(%rax),%xmm0"),
            (0x8AD1C4, "movaps", "%xmm0,-0x20(%rbp)"),
            (0x8AD1C8, "leaq", "-0x20(%rbp),%rcx"),
            (0x8AD1D3, "testl", "%eax,%eax"),
            (0x8AD1DB, "movq", "$0x0,0x178(%rsi)"),
            (0x8AD1E6, "movl", "$0x0,0x180(%rsi)"),
            (0x8AD308, "cmpq", "$0x0,0xb8(%rsi)"),
            (0x8AD3D3, "movq", "0xe0(%rsi),%rax"),
            (0x8AD3DA, "movl", "0x60(%rax),%ebx"),
            (0x8AD3E7, "movq", "%rax,%r14"),
            (0x8AD3EA, "movq", "%rsi,(%rax)"),
            (0x8AD3ED, "leaq", "-0x28(%rbp),%rax"),
            (0x8AD3F1, "movq", "%rax,0x28(%rsp)"),
            (0x8AD3F6, "movl", "$0x0,0x20(%rsp)"),
            (0x8AD409, "movq", "%r14,%r9"),
            (0x8AD412, "movq", "%rax,-0x30(%rbp)"),
            (0x8AD416, "testq", "%rax,%rax"),
            (0x8AD433, "movl", "-0x28(%rbp),%r14d"),
            (0x8AD437, "testl", "%r14d,%r14d"),
            (0x8AD445, "cmpl", "%eax,%r14d"),
            (0x8AD44E, "movups", "-0x30(%rbp),%xmm0"),
            (0x8AD452, "movaps", "%xmm0,-0x20(%rbp)"),
            (0x8AD456, "leaq", "-0x20(%rbp),%rcx"),
            (0x8AD461, "testl", "%eax,%eax"),
            (0x8AD478, "movq", "0xe0(%rsi),%rcx"),
            (0x8AD47F, "movl", "%ebx,%edx"),
            (0x8ADAC9, "movq", "0xe0(%rsi),%rcx"),
            (0x8ADAD0, "testq", "%rcx,%rcx"),
            (0x8ADAD5, "movq", "(%rcx),%rax"),
            (0x8ADAD8, "movq", "(%rax),%rax"),
            (0x8ADADB, "movl", "$0x1,%edx"),
        )),
        ("instance_teardown_thread_entry", (
            (0x8C3338, "movq", "(%rcx),%rbx"),
            (0x8C333B, "movq", "0xe0(%rbx),%rdi"),
            (0x8C3347, "movq", "%rdi,%rcx"),
            (0x8C334A, "movl", "%eax,%edx"),
            (0x8C3351, "movq", "0xb8(%rbx),%rcx"),
            (0x8C3358, "movq", "$0x0,0xb8(%rbx)"),
            (0x8C3363, "testq", "%rcx,%rcx"),
            (0x8C3368, "movq", "(%rcx),%rax"),
            (0x8C336B, "movq", "(%rax),%rax"),
            (0x8C336E, "movl", "$0x1,%edx"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("instance_thread_start_candidate", 0x8AEBF1, "je", 0x8AEC37),
        ("instance_thread_entry", 0x8C40D8, "je", 0x8C40EB),
        ("instance_teardown_candidate", 0x8AD1A7, "je", 0x8AD297),
        ("instance_teardown_candidate", 0x8AD1B4, "je", 0x8ADC18),
        ("instance_teardown_candidate", 0x8AD1D5, "jne", 0x8ADC22),
        ("instance_teardown_candidate", 0x8AD310, "je", 0x8AD490),
        ("instance_teardown_candidate", 0x8AD419, "je", 0x8ADC2C),
        ("instance_teardown_candidate", 0x8AD43A, "je", 0x8ADC41),
        ("instance_teardown_candidate", 0x8AD448, "je", 0x8ADC4B),
        ("instance_teardown_candidate", 0x8AD463, "jne", 0x8ADC55),
        ("instance_teardown_candidate", 0x8ADAD3, "je", 0x8ADAE6),
        ("instance_teardown_thread_entry", 0x8C3366, "je", 0x8C3379),
    ):
        branch(label, site, mnemonic, target)
    for label, site in (("instance_thread_entry", 0x8C40E5),
                        ("instance_teardown_candidate", 0x8ADAE0),
                        ("instance_teardown_thread_entry", 0x8C3373)):
        cfg_call(label, site)
    require([site for site, item in decoded["instance_thread_entry"].items()
             if "0xc(%rbp)" in item.operands] == [0x8C35AE, 0x8C40FA])
    # Both initializer callbacks originate in one setup frame and use the same instance address.
    for label, site, target, suffix in (
        ("server_setup_candidate", 0x3BB47, 0x67400, ",%rax"),
        ("server_setup_candidate", 0x3BD77, 0x68D20, ",%rax"),
        ("host_operation_construct", 0x8A3423, 0x799B760, ",%rcx"),
        ("network_factory_construct_candidate", 0xB10561, 0x79A7B88, ",%rax"),
    ):
        rip(label, site, "leaq", target, suffix)
    rip("host_operation_reference", 0x68D27, "movq", 0x80D20F0, ",%r8")
    require(struct.unpack("<Q", pe.read(0x80D20F0, 8))[0] == IMAGE_BASE + 0x79507D0)
    require(instruction("cfg_static_dispatch", 0x79507D0, "jmpq", "*%rax").raw == b"\xff\xe0")
    for label, sites in (
        ("server_setup_candidate", (
            (0x35FD9, "leaq", "0x80(%rsp),%rbp"),
            (0x3B796, "leaq", "0x8a0(%rbp),%r12"),
            (0x3BB4E, "movq", "%rax,0x2580(%rbp)"),
            (0x3BB55, "leaq", "0x1ce0(%rbp),%rax"),
            (0x3BB5C, "movq", "%rax,0x2588(%rbp)"),
            (0x3BCA5, "movq", "%r12,0x1d58(%rbp)"),
            (0x3BD61, "leaq", "0x1ba0(%rbp),%rdi"),
            (0x3BD68, "leaq", "0x1d58(%rbp),%rdx"),
            (0x3BD6F, "movq", "%rdi,%rcx"),
            (0x3BD7E, "movq", "%rax,0x25d0(%rbp)"),
            (0x3BD85, "movq", "%rdi,0x25d8(%rbp)"),
            (0x3BD8C, "leaq", "0x8a0(%rbp),%rcx"),
            (0x3BD93, "leaq", "0x2040(%rbp),%rdx"),
        )),
        ("host_operation_construct", (
            (0x8A3420, "movq", "%rcx,%rax"),
            (0x8A342A, "movq", "%rcx,(%rax)"),
            (0x8A342D, "movups", "(%rdx),%xmm0"),
            (0x8A3430, "movups", "0x10(%rdx),%xmm1"),
            (0x8A3434, "movups", "%xmm0,0x8(%rax)"),
            (0x8A3438, "movups", "%xmm1,0x18(%rax)"),
            (0x8A343C, "movq", "0x20(%rdx),%rcx"),
            (0x8A3440, "movq", "%rcx,0x28(%rax)"),
            (0x8A3444, "retq", ""),
        )),
        ("host_operation_reference", (
            (0x68D20, "movq", "(%rcx),%rax"),
            (0x68D23, "movq", "0x10(%rax),%rax"),
            (0x68D2E, "jmpq", "*%r8"),
        )),
        ("instance_initialize", (
            (0x8A35C3, "movq", "%rdx,%r13"),
            (0x8A3A44, "movq", "%r13,0x16f8(%rbp)"),
            (0x8A3B60, "movq", "0x16f8(%rbp),%r13"),
            (0x8A5470, "movq", "0x16f8(%rbp),%r13"),
            (0x8A6643, "movq", "0x16f8(%rbp),%r13"),
            (0x8A66DF, "movq", "0x16f8(%rbp),%r13"),
            (0x8A7A93, "movq", "0x16f8(%rbp),%r13"),
            (0x8A7D29, "movq", "0x16f8(%rbp),%r13"),
            (0x8A7E38, "movq", "0x16f8(%rbp),%r13"),
            (0x8A8B4C, "movq", "0x16f8(%rbp),%r13"),
            (0x8A4B9A, "movq", "0x540(%r13),%rax"),
            (0x8A4BA1, "movq", "0x548(%r13),%rdx"),
            (0x8A4BA8, "leaq", "0x690(%rbp),%rcx"),
            (0x8A4BAF, "leaq", "0x1150(%rbp),%r8"),
            (0x8A4BBC, "movq", "0x690(%rbp),%rax"),
            (0x8A4BC3, "movq", "$0x0,0x690(%rbp)"),
            (0x8A4BD5, "movq", "%rax,0xb8(%rdi)"),
            (0x8A86B9, "movq", "0x590(%r13),%rax"),
            (0x8A86C0, "movq", "0x598(%r13),%rcx"),
            (0x8A86C7, "leaq", "0x1150(%rbp),%rdx"),
        )),
        ("minecraft_builder_candidate", (
            (0x6740F, "leaq", "0x80(%rsp),%rbp"),
            (0x6744A, "movq", "%rcx,%rsi"),
            (0x674F6, "xorps", "%xmm0,%xmm0"),
            (0x674F9, "movups", "%xmm0,0x248(%rbp)"),
            (0x675FE, "leaq", "0x248(%rbp),%r15"),
            (0x6763E, "leaq", "0x1a8(%rbp),%rcx"),
            (0x67645, "leaq", "0x330(%rbp),%rdx"),
            (0x67655, "movq", "0x248(%rbp),%rax"),
            (0x6765C, "testq", "%rax,%rax"),
            (0x6766E, "movq", "0x330(%rbp),%rax"),
            (0x67675, "testq", "%rax,%rax"),
            (0x6767A, "movq", "(%rax),%rax"),
            (0x6767D, "leaq", "0x330(%rbp),%rcx"),
            (0x67684, "movq", "%r15,%rdx"),
            (0x6768D, "movq", "0x330(%rbp),%rax"),
            (0x67698, "movq", "$0x0,0x330(%rbp)"),
            (0x676A3, "movq", "%rax,0x248(%rbp)"),
            (0x676EF, "leaq", "0x1a8(%rbp),%rdx"),
            (0x676F6, "movq", "%rax,0x380(%rbp)"),
            (0x676FD, "movq", "%rax,%rcx"),
            (0x67705, "movq", "0x380(%rbp),%rax"),
            (0x6770C, "movq", "%rax,(%rsi)"),
        )),
        ("network_factory_construct_candidate", (
            (0xB10559, "movq", "$0x0,0x8(%rdx)"),
            (0xB10568, "movq", "%rdx,0x1c8(%rbp)"),
            (0xB1056F, "movq", "%rax,(%rdx)"),
            (0xB105B3, "movq", "0x1c8(%rbp),%rsi"),
            (0xB10755, "movq", "%rax,0x8(%rsi)"),
        )),
        ("factory_payload_move", (
            (0x123C0, "movq", "0x8(%rcx),%rax"),
            (0x123C4, "movq", "%rax,0x8(%rdx)"),
            (0x123C8, "retq", ""),
        )),
        ("minecraft_constructor_candidate", (
            (0xB10BC2, "movq", "%rdx,%rsi"),
            (0xB10BC5, "movq", "%rcx,%rdi"),
            (0xB10D17, "movq", "%rdi,0x70(%rbp)"),
            (0xB10EEB, "movq", "0x70(%rbp),%rcx"),
            (0xB10EF6, "leaq", "0x160(%rcx),%rdx"),
            (0xB10F04, "movq", "0xa0(%rsi),%rax"),
            (0xB10F0B, "testq", "%rax,%rax"),
            (0xB10F14, "leaq", "0xa0(%rsi),%rdi"),
            (0xB10F1B, "movq", "(%rax),%rax"),
            (0xB10F1E, "movq", "%rdi,%rcx"),
            (0xB10F27, "movq", "(%rdi),%rax"),
            (0xB10F2E, "movq", "$0x0,0xa0(%rsi)"),
            (0xB10F39, "movq", "0x70(%rbp),%rcx"),
            (0xB10F3D, "movq", "%rax,0x160(%rcx)"),
        )),
        ("host_operation_closure", (
            (0x8C090C, "movq", "0x8(%rcx),%rax"),
            (0x8C0914, "movq", "0xb8(%rax),%r12"),
            (0x8C092A, "movq", "0x8(%rcx),%rax"),
            (0x8C0942, "movq", "0xe0(%rax),%rax"),
            (0x8C0949, "movq", "%rax,0x68(%rbp)"),
            (0x8C0AA7, "movq", "0x68(%rbp),%rax"),
            (0x8C0AAB, "movq", "%rax,0x48(%rsp)"),
            (0x8C0AE7, "movq", "%r12,%rcx"),
        )),
        ("host_multiplayer", (
            (0xB146E0, "pushq", "%rbp"), (0xB146E1, "pushq", "%r15"),
            (0xB146E3, "pushq", "%r14"), (0xB146E5, "pushq", "%r12"),
            (0xB146E7, "pushq", "%rsi"), (0xB146E8, "pushq", "%rdi"),
            (0xB146E9, "pushq", "%rbx"),
            (0xB146EA, "subq", "$0x130,%rsp"),
            (0xB146F1, "leaq", "0x80(%rsp),%rbp"),
            (0xB14711, "movq", "%rcx,%rsi"),
            (0xB1481E, "movq", "0x138(%rbp),%r9"),
            (0xB14861, "movq", "%r9,0x48(%rbp)"),
            (0xB14890, "leaq", "0x160(%rsi),%rdx"),
            (0xB14897, "movq", "0x160(%rsi),%rax"),
            (0xB1489E, "movq", "0x10(%rax),%rax"),
            (0xB148A2, "leaq", "0x98(%rbp),%rcx"),
            (0xB148A9, "leaq", "0x10(%rbp),%rdi"),
            (0xB148AD, "movq", "%rdi,%r8"),
        )),
        ("network_factory_invoke", (
            (0xB2176D, "movq", "%r8,%rdi"),
            (0xB21773, "movq", "0x8(%rdx),%r15"),
            (0xB218A9, "movq", "0x38(%rdi),%rax"),
            (0xB218AD, "movq", "%rax,0x58(%rbp)"),
            (0xB21B5B, "movq", "0x58(%rbp),%r8"),
            (0xB21B5F, "movq", "%r8,0x90(%rsp)"),
        )),
        ("handler_construct_wrapper", (
            (0xB21F70, "pushq", "%rbp"), (0xB21F71, "pushq", "%r15"),
            (0xB21F73, "pushq", "%r14"), (0xB21F75, "pushq", "%r13"),
            (0xB21F77, "pushq", "%r12"), (0xB21F79, "pushq", "%rsi"),
            (0xB21F7A, "pushq", "%rdi"), (0xB21F7B, "pushq", "%rbx"),
            (0xB21F7C, "subq", "$0x1c8,%rsp"),
            (0xB21F83, "leaq", "0x80(%rsp),%rbp"),
            (0xB220E5, "movq", "0x220(%rbp),%r10"),
            (0xB22157, "movq", "%r10,0x90(%rsp)"),
        )),
        ("ctor", (
            (0x660810, "pushq", "%rbp"), (0x660811, "pushq", "%r15"),
            (0x660813, "pushq", "%r14"), (0x660815, "pushq", "%r12"),
            (0x660817, "pushq", "%rsi"), (0x660818, "pushq", "%rdi"),
            (0x660819, "pushq", "%rbx"),
            (0x66081A, "subq", "$0x2c0,%rsp"),
            (0x660821, "leaq", "0x80(%rsp),%rbp"),
            (0x660844, "movq", "%rcx,%r14"),
            (0x6608A1, "movq", "%r14,0x220(%rbp)"),
            (0x660FD6, "movq", "0x310(%rbp),%rbx"),
            (0x660FEB, "leaq", "0x1a0(%rbp),%rcx"),
            (0x660FF2, "movq", "%rbx,%r8"),
            (0x660FFA, "movq", "0x1a0(%rbp),%rax"),
            (0x66100C, "movq", "0x220(%rbp),%rcx"),
            (0x661013, "movq", "%rax,0x458(%rcx)"),
            (0x661115, "leaq", "0x208(%rbp),%rcx"),
            (0x66111C, "movq", "%rbx,%r8"),
            (0x66117F, "movq", "0x208(%rbp),%rcx"),
            (0x661191, "movq", "%rcx,0xe0(%rbp)"),
            (0x661198, "leaq", "0xe0(%rbp),%rdx"),
            (0x6618B3, "leaq", "0x30(%rbp),%rcx"),
            (0x6618B7, "movq", "%rbx,%r8"),
            (0x6618BF, "movq", "0x30(%rbp),%rax"),
            (0x6618CB, "movq", "0x220(%rbp),%rdx"),
            (0x6618D9, "movq", "%rax,0x468(%rdx)"),
        )),
        ("task_group_factory_candidate", (
            (0x44E0, "movq", "%r8,%rdi"),
            (0x45B3, "movq", "%rdi,%r8"),
        )),
        ("manager_constructor_candidate", (
            (0x4A5A9C, "movq", "%rdx,-0x40(%rbp)"),
            (0x4A5B4A, "movq", "-0x40(%rbp),%rcx"),
            (0x4A5B4E, "movq", "(%rcx),%rax"),
            (0x4A5B51, "movq", "$0x0,(%rcx)"),
        )),
    ):
        for site, mnemonic, operands in sites:
            instruction(label, site, mnemonic, operands)
    for label, site, mnemonic, target in (
        ("minecraft_builder_candidate", 0x6765F, "je", 0x6766E),
        ("minecraft_builder_candidate", 0x67678, "je", 0x67696),
        ("minecraft_builder_candidate", 0x67694, "jmp", 0x67698),
        ("minecraft_constructor_candidate", 0xB10F12, "je", 0xB10F2C),
        ("minecraft_constructor_candidate", 0xB10F2A, "jmp", 0xB10F2E),
    ):
        branch(label, site, mnemonic, target)
    for label, site in (("instance_initialize", 0x8A4BB6), ("instance_initialize", 0x8A86CE),
                        ("minecraft_builder_candidate", 0x67687),
                        ("minecraft_constructor_candidate", 0xB10F21), ("host_multiplayer", 0xB148B0)):
        cfg_call(label, site)
    return {
        "status": "verified", "scope": "static-evidence-only", "sha256": PINNED_SHA256,
        "image_base": hex(IMAGE_BASE),
        "functions": [{"label": label, "start_rva": hex(start), "end_rva_exclusive": hex(end),
                       "unwind_rva": hex(unwind)} for label, (start, end, unwind) in FUNCTIONS.items()],
        "leaf_ranges": [{"label": label, "start_rva": hex(start), "end_rva_exclusive": hex(end),
                         "basis": "validated-caller-or-table-and-exact-body", "has_exception_entry": False}
                        for label, (start, end) in LEAF_RANGES.items()],
        "anchors": [{"label": label, "string_rva": hex(rva), "reference_rva": hex(site)}
                    for label, rva, site, _ in ANCHORS],
        "direct_calls": [{"caller": label, "site_rva": hex(site), "target_rva": hex(target)}
                         for label, site, target in CALLS],
        "vtable_entries": [{"entry_rva": hex(site), "target_rva": hex(target)}
                           for site, target in VTABLES],
        "exception_cleanup": eh_reports,
        "no_language_handler_functions": list(no_handler_labels),
        "import_thunks": [{"thunk_rva": hex(thunk), "iat_rva": hex(slot), "symbol": symbol.decode("ascii")}
                          for thunk, slot, _, symbol in IMPORT_THUNKS],
        "thread_creation_import": {"iat_rva": "0x80d8298", "symbol": "_beginthreadex",
                                   "call_sites": [{"caller": label, "site_rva": hex(site)}
                                                  for label, site in thread_creation_sites]},
        "verified_facts": [
            {"label": "constructor-primary-and-secondary-vtable-writes",
             "site_rvas": ["0x660910", "0x660917", "0x66091a", "0x660921"],
             "target_rvas": ["0x7990750", "0x7990780"]},
            {"label": "login-primary-vtable-slot-0x18-dispatch",
             "site_rvas": ["0x674e4c", "0x674e57", "0x674e5a", "0x674e5e", "0x674e62", "0x674e66",
                           "0x674e69", "0x674e6c"], "cfg_dispatch_rva": "0x80d20f0"},
            {"label": "caller-optional-discriminator-and-skip-branch",
             "site_rvas": ["0x674e72", "0x674e79", "0x674e7b"], "skip_rva": "0x67554a"},
            {"label": "validated-login-verdict-closure-binding", "site_rvas": ["0x676a53", "0x676a5a"],
             "table_rva": "0x7991950", "callback_rva": "0x6a9270"},
            {"label": "final-verdict-slot-0x20-cfg-dispatch",
             "site_rvas": ["0x677184", "0x677195", "0x677199", "0x67719b", "0x67719e", "0x6771a2",
                           "0x6771a5", "0x6771a7", "0x6771a9", "0x6771af", "0x6771b2", "0x6771b5",
                           "0x6771b9", "0x6771cc", "0x6771cf", "0x6771d2", "0x6771d5"],
             "skip_rva": "0x6771dd", "cfg_dispatch_rva": "0x80d20f0"},
            {"label": "decoded-branch-destinations",
             "site_rvas": ["0x674e7b", "0x677199", "0x6771a5", "0x6771a9"],
             "target_rvas": ["0x67554a", "0x6771dd", "0x67720c", "0x677398"]},
            {"label": "native-protocol-int32-comparison",
             "site_rvas": ["0x6776e6", "0x6776ea", "0x6776f5"],
             "constant_rva": "0x79838ec", "constant_int32": 975},
            {"label": "validated-login-async-manager-call",
             "site_rvas": ["0x6768ad", "0x6768b0", "0x6768b7", "0x6768bd", "0x6768c4", "0x6768c9",
                           "0x6768d0", "0x6768d3"], "target_rva": "0x4a6050"},
            {"label": "async-expiry-closure-submission",
             "site_rvas": ["0x4a66c4", "0x4a66cb", "0x4a66d2", "0x4a66d9", "0x4a6716", "0x4a675f"],
             "table_rva": "0x7986ae0", "callback_rva": "0x4ba6c0"},
            {"label": "nested-expiry-closure-submission",
             "site_rvas": ["0x4ba6de", "0x4ba6e2", "0x4ba723", "0x4ba72a", "0x4ba72e", "0x4ba732",
                           "0x4ba75e", "0x4ba78f", "0x4ba87b"],
             "table_rva": "0x7986af8", "callback_rva": "0x4ba870", "tail_target_rva": "0x4a7c00"},
            {"label": "pending-result-conditional-virtual-tail-dispatch",
             "site_rvas": ["0x4a7d12", "0x4a7d14", "0x4a7d1b", "0x4a7d1f", "0x4a7d25", "0x4a7d27",
                           "0x4a7d37", "0x4a7d3e", "0x4a7d42", "0x4a7d56"]},
            {"label": "deferred-login-shared-pair-retain-and-call",
             "site_rvas": ["0x6b6b12", "0x6b6b1c", "0x6b6b1e", "0x6b6b1f", "0x6b6b3b", "0x6b6b42",
                           "0x6b6b47", "0x6b6b55", "0x6b6b5a"]},
            {"label": "validated-login-normal-path-shared-pair-release",
             "site_rvas": ["0x6768b0", "0x676905", "0x676915", "0x676916", "0x676924", "0x67692b",
                           "0x676c71", "0x676c7d", "0x676c8c", "0x676c92", "0x676ca2", "0x676cdf",
                           "0x676ce6", "0x676cef", "0x676cfe", "0x676d04", "0x676d14"]},
            {"label": "task-submission-numeric-state-branches-and-pair-ownership",
             "site_rvas": ["0xf99ba7", "0xf99bad", "0xf99bb0", "0xf99bb6", "0xf99bb9", "0xf99bbb",
                           "0xf99bbe", "0xf99bfb", "0xf99c15", "0xf99c20", "0xf99c2a", "0xf99c33",
                           "0xf99c42", "0xf99c48", "0xf99c58"],
             "branch_target_rvas": ["0xf99c26", "0xf99bd6", "0xf99be7"]},
            {"label": "disconnect-first-match-call-before-mark",
             "site_rvas": ["0x67259c", "0x6725e4", "0x6727ba", "0x6727bf", "0x6727cd", "0x4a6f45",
                           "0x4a6f60", "0x4a6f64", "0x4a6f6c", "0x4a6f77", "0x4a6f84", "0x4a6f8a"],
             "node_flag_offset": "0x28", "proves_completed_cancellation": False},
            {"label": "completion-missing-or-marked-entry-result-branch",
             "site_rvas": ["0x4a75ae", "0x4a75b1", "0x4a75b3", "0x4a75b7", "0x4a75c0", "0x4a7642",
                           "0x4a764b", "0x4a7653"], "node_flag_offset": "0x28", "result_byte": 4},
            {"label": "manager-constructor-table-and-normal-destruction-order",
             "site_rvas": ["0x6611ad", "0x6611c0", "0x4a5ae2", "0x4a5ae9", "0x4a5b58", "0x4b844b",
                           "0x4a5f17", "0x4a5f45", "0x4a5fd5", "0x4a5fdf", "0x4a6009", "0xf9d003"],
             "table_rva": "0x7985fb0", "normal_order": ["task-group-processing", "task-group-destruction",
                 "pending-container-cleanup-call", "nonowner-invalidation-call"]},
            {"label": "handler-normal-task-and-manager-destruction-order",
             "site_rvas": ["0x6630a9", "0x6630d7", "0x6630e3", "0x663111", "0x663411", "0x66342e", "0x66344b"],
             "destroyed_field_offsets": ["0x468", "0x460", "0x458"]},
            {"label": "task-group-constructor-table-and-destructor-processing-call",
             "site_rvas": ["0x660ff5", "0x6618ba", "0x45b6", "0x45bf", "0xf98b1b", "0xf98b22",
                           "0xfb7bfb", "0xf98da7", "0xf98dcf"], "table_rva": "0x79eff20"},
            {"label": "group-processing-state-restore-and-head-sentinel-path",
             "site_rvas": ["0xf9a436", "0xf9a43e", "0xf990b8", "0xf990be", "0xf990c6", "0xf99218",
                           "0xf9921b", "0xf99278", "0xf9927f", "0xf99288", "0xf99297", "0xf992a7",
                           "0xf6cb10", "0xf6cb17", "0xf6cb90", "0xf6cb97"],
             "sentinel_rva": "0x99c4f30", "proves_all_work_finished": False},
            {"label": "child-cancel-state-and-synchronous-notification",
             "site_rvas": ["0x4e0c43", "0x4e0c50", "0x4e0c76", "0x4e0c7a", "0x4e008b", "0x4e00c8",
                           "0x4df5f1", "0x4df5f9", "0x4df609", "0x4df615", "0x4df62f", "0x4df657"],
             "child_state_value": 2, "notification_list_offset": "0x70"},
            {"label": "aggregate-last-child-state-and-inline-continuations",
             "site_rvas": ["0x4e09d0", "0x4e1134", "0x4e120a", "0x4e120e", "0x4e1225", "0x4e1230",
                           "0x4e1483", "0x4e148a", "0x4e1492", "0x4e1499", "0x4e149c", "0x4e128d",
                           "0x4e12b7"], "notification_list_offset": "0x78"},
            {"label": "dependency-ready-weak-lock-and-group-requeue",
             "site_rvas": ["0x4bb4f6", "0x4bb518", "0x4bc784", "0x4bc7c5", "0x4bc7d0", "0x4bc7d8",
                           "0x4bc7d9", "0x4bc7de", "0x4bc867", "0x4bc872", "0x4bc87e", "0x4bc8d4",
                           "0x4bc8df", "0x4bc8e5"], "group_requeue_rva": "0xf9bf20"},
            {"label": "login-continuation-false-async-queued-transfer",
             "site_rvas": ["0x4a68c0", "0x4ba8a8", "0x4ba8bc", "0x4baaba", "0xf6c815", "0xf9bf5d",
                           "0xf9bf64", "0xf9c0b5", "0xf707ef", "0xf9c3f4", "0xf6e16d", "0xf6e170",
                           "0xf6d370", "0xf6d40e", "0xf71a0c", "0xf71a14", "0xf71a19"],
             "body_verdict_call_rva": "0x4bcaaa", "proves_no_concurrent_consumer": False},
            {"label": "scheduler-recorded-owner-id-gate",
             "site_rvas": ["0xf7023b", "0xf70240", "0xf70243", "0xf7024c", "0xf7024e"],
             "thread_id_import_thunk_rva": "0x7970bb0", "proves_snh_thread_identity": False},
            {"label": "fh3-selected-cleanup-actions-and-call-states",
             "func_info_rvas": [item["func_info_rva"] for item in eh_reports],
             "site_rvas": ["0x677138", "0x6770e8", "0x677098", "0x4e011a", "0x4df7b7", "0x4df7c0",
                           "0x4e13b7", "0x4bc944"], "proves_all_cleanup_paths": False},
            {"label": "selected-destructor-exception-actions-terminate",
             "site_rvas": ["0x663c64", "0x4a603f"], "terminate_import_thunk_rva": "0x7970ef0"},
            {"label": "task-body-return-before-normal-publication-event",
             "site_rvas": ["0x4bb6b1", "0x4bb6bb", "0x4bbab7", "0x4bbabb", "0x4bbad8", "0x4bbb20",
                           "0x4bc4c4", "0x4bc501", "0x4bc602", "0x4bc60d", "0x4bc5b2", "0x4bbb51",
                           "0x4bbbd0", "0x4bbbd9"], "event": 6,
             "scope": "normal-return-through-this-run-invocation", "proves_unique_publisher": False},
            {"label": "event-six-terminal-state-and-unlocked-list-publication",
             "site_rvas": ["0x4bac2d", "0x4bac75", "0x4bad62", "0x4bad70", "0x4bad73", "0x4bae84",
                           "0x4bae8b", "0x4bad7d", "0x4bad8e", "0xdae7", "0xdaee", "0xdaf6", "0xdafd",
                           "0xdb00", "0x4baef9", "0x4bafd5", "0x4bb01c", "0x4bb020", "0x4bb023"],
             "accepted_states": [2, 3], "published_state": 6, "callback_stride": "0x48"},
            {"label": "public-cancel-running-state-becomes-pending-cancel",
             "site_rvas": ["0x4bb970", "0x4bb975", "0x4bb97b", "0x4bbe80", "0x4bbe89", "0x4bbe8f",
                           "0x4bacbf", "0x4bacc2", "0x4bacd0", "0x4bacd3", "0x4bacd9", "0x4bace6",
                           "0x4bb216", "0x4bb21f", "0x4bb222", "0x4baf66"],
             "event": 4, "from_state": 2, "to_state": 3, "proves_all_cancel_paths": False},
            {"label": "result-registration-terminal-inline-or-shared-list",
             "site_rvas": ["0x4bbf0c", "0x4bbf17", "0x4bbf38", "0x4bbf3f", "0xf6cc20", "0xf6cc23",
                           "0x4bbf46", "0x4bbf4c", "0x4bbf65", "0x4bbf6c", "0x4bc076", "0x4bc0a8",
                           "0x4bc114", "0x4bc120"], "terminal_predicate": "unsigned-state-greater-or-equal-four",
             "result_offset_in_task": "0x70", "mutex_offset_in_task": "0x128", "list_offset_in_task": "0x180"},
            {"label": "current-task-tls-scope-and-post-notification-group-completion",
             "site_rvas": ["0xf6c728", "0xf6c72f", "0xf6c740", "0xf6c755", "0xf6c78c", "0x4baf73",
                           "0x4bb078", "0x4bb081", "0xf6cba8", "0xf6cbaf", "0xf6cbb6", "0xf6cbc3"],
             "tls_offset": "0xc58", "proves_task_or_owner_retention": False},
            {"label": "final-task-dependency-weak-callback-and-requeue",
             "site_rvas": ["0x676b4b", "0x6a7407", "0x6a7ee9", "0x6a7ef7", "0x6a7f7d", "0x6a7fb6",
                           "0x6a7fd4", "0x6a7fd8", "0x6a8f64", "0x6a8f9e", "0x6a8fb8", "0x6a8fb9",
                           "0x6a8fbe", "0x6a9024", "0x6a902b", "0x6a9030", "0x6a9086", "0x6a9091",
                           "0x6a9097"], "callback_rva": "0x6a8f60", "snh_body_rva": "0x6a9270"},
            {"label": "capture-cleanup-and-manager-post-call-use",
             "site_rvas": ["0x6a9206", "0x6a922b", "0x6a9237", "0x6a924c", "0x4bca8e", "0x4bcaaa",
                           "0x4bcc0d"], "proves_captured_owner_lifetime": False},
            {"label": "executor-task-pair-retention-across-normal-run",
             "site_rvas": ["0xf6e8da", "0xf6ed2a", "0xf6ed3d", "0xf6edab", "0xf6edcd", "0xf6edd1",
                           "0xf6edd7", "0xf6eddd", "0xf6ee74", "0xf6ee7b", "0xf6ee88", "0xf6ee9d"],
             "proves_captured_owner_lifetime": False},
            {"label": "selected-body-dispatch-and-run-unwind-cleanup",
             "site_rvas": ["0x4bc60d", "0x4bc705", "0x4bc709", "0x51322", "0x51337", "0x51385",
                           "0x4bbb20", "0x4bbc2d", "0xb520", "0x4bbc69", "0x4bbc6d"],
             "run_cleanup_states": [2, 1, -1], "dispatch_has_local_catch": False, "run_has_local_catch": False},
            {"label": "executor-run-cxx-unwind-reaches-terminate",
             "site_rvas": ["0xf6edd7", "0xf6ef18", "0xf6ef1d"], "func_info_rva": "0x83bb428",
             "protected_state": 0, "unwind_action_rva": "0xf6ef00", "has_local_catch": False,
             "scope": "cxx-exception-unwinding-through-this-run-call", "runtime_exception_exercised": False},
            {"label": "instance-scheduler-construction-and-initial-owner-id",
             "site_rvas": ["0x8a3f72", "0x8a3f85", "0xf6faef", "0xf6faf3", "0xf6fb04", "0xf6fb1e",
                           "0xf6fb23", "0xf9d1df"], "instance_scheduler_offset": "0xe0",
             "scheduler_pool_offset": "0x50", "scheduler_owner_id_offset": "0x60",
             "scope": "selected-initializer-construction-stores"},
            {"label": "initial-coroutine-worker-transfer-and-nonthreaded-start",
             "site_rvas": ["0xf9d0db", "0xf9d0e1", "0xf9d2dc", "0xf9d2df", "0xf6dcbc", "0xf6dd98",
                           "0xf9d308", "0x21e242", "0x21e249", "0x21e43b", "0x21e442", "0xf9d333",
                           "0xf9d336", "0xf9d33a", "0xf9d33e", "0xf6e27b", "0xf6e345", "0xf6e34c"],
             "thread_flag": 0, "start_state": 2, "scope": "initial-empty-vector-path",
             "proves_pool_never_adds_threaded_workers": False},
            {"label": "group-owner-gated-consumer-and-first-worker-binding",
             "site_rvas": ["0xf98b9d", "0xf9bd4e", "0xf9bd62", "0xf70240", "0xf7024e", "0xf70345",
                           "0xf6fe89", "0xf6ffb0", "0xf6ffb4", "0xf6ffb8", "0xf6ffdd", "0xf6ffe3",
                           "0xf6ffe5", "0xf6ffea", "0xf6fff3", "0xf6fffc"],
             "worker_id_offset": "0x60", "tls_worker_offset": "0xc60", "proves_exclusive_consumer": False},
            {"label": "scheduler-owner-change-conditionally-clears-first-worker-id",
             "site_rvas": ["0xf707a0", "0xf707a3", "0xf707a5", "0xf707a8", "0xf707ac", "0xf707b0",
                           "0xf707b3", "0xf707ba"], "same_id_path": "return-without-clearing-worker",
             "resolver_name_verified": False},
            {"label": "instance-thread-normal-disposal-before-creator-id-restoration",
             "site_rvas": ["0x8aeba6", "0x8aebbf", "0x8aebc2", "0x8aebd6", "0x8aebe4", "0x8aec04",
                           "0x8c350e", "0x8c35ae", "0x8c35c1", "0x8c35cb", "0x8c40c3", "0x8c40ca",
                           "0x8c40e5", "0x8c40ee", "0x8c40fa", "0x8c40fd", "0x8c4104"],
             "restored_id_source": "thread-start-caller", "scope": "selected-normal-exit-path",
             "proves_exceptional_owner_restoration": False},
            {"label": "temporary-teardown-thread-join-before-saved-owner-restoration",
             "site_rvas": ["0x8ad1ce", "0x8ad1d5", "0x8ad310", "0x8ad3d3", "0x8ad3da", "0x8ad3fe",
                           "0x8ad40c", "0x8c333b", "0x8c3342", "0x8c334c", "0x8c3358", "0x8c3373",
                           "0x8ad45c", "0x8ad463", "0x8ad47f", "0x8ad481", "0x8ad493", "0x8adae0"],
             "restored_id_source": "scheduler-owner-before-temporary-thread",
             "scope": "non-null-minecraft-and-successful-create-join-path",
             "proves_reentrant_raw_owner_safety": False},
            {"label": "native-setup-builder-and-host-share-initialized-instance",
             "site_rvas": ["0x3b796", "0x3bb47", "0x3bb4e", "0x3bb5c", "0x3bca5", "0x3bd68",
                           "0x3bd72", "0x8a3434", "0x3bd77", "0x3bd7e", "0x3bd85", "0x3bd8c",
                           "0x3bd93", "0x3bd9a", "0x8a3a44", "0x8a3b60", "0x8a7e38", "0x8a4b9a",
                           "0x8a4bb6", "0x8a4bd5", "0x8a86b9",
                           "0x8a86ce", "0x68d23", "0x68d2e"],
             "setup_frame_offsets": {"instance": "0x8a0", "init_arguments": "0x2040",
                                     "minecraft_builder": "0x2580", "host_reference": "0x25d0"},
             "scope": "selected-native-setup-path-not-all-callers-or-runtime-replacements"},
            {"label": "network-factory-two-moves-into-minecraft-callable",
             "site_rvas": ["0x6763e", "0x67645", "0x67650", "0xb10561", "0xb10568", "0xb1056f",
                           "0xb10755", "0x6767a", "0x67687", "0x123c0", "0x123c4", "0x67698",
                           "0x676a3", "0x676ef", "0x67700", "0x6770c", "0xb10ef6", "0xb10f04",
                           "0xb10f1b", "0xb10f21", "0xb10f2e", "0xb10f3d"],
             "table_rva": "0x79a7b88", "move_rva": "0x123c0", "invoke_rva": "0xb21740",
             "constructor_argument_callable_offset": "0xa0", "minecraft_callable_offset": "0x160",
             "proves_capture_lifetime": False},
            {"label": "selected-cfg-dispatch-static-slot-and-rax-target",
             "site_rvas": ["0x67687", "0xb10f21", "0xb148b0", "0x68d27", "0x79507d0"],
             "pointer_slot_rva": "0x80d20f0", "static_target_rva": "0x79507d0",
             "runtime_slot_attested": False},
            {"label": "host-pairs-instance-minecraft-with-instance-scheduler",
             "site_rvas": ["0x8c090c", "0x8c0914", "0x8c092a", "0x8c0942", "0x8c0949", "0x8c0aa7",
                           "0x8c0aab", "0x8c0ae7", "0x8c0aed", "0xb1481e", "0xb14861", "0xb14890",
                           "0xb14897", "0xb1489e", "0xb148ad", "0xb148b0"],
             "instance_fields": {"minecraft": "0xb8", "scheduler": "0xe0"},
             "factory_argument_scheduler_offset": "0x38", "scope": "selected-host-factory-dispatch"},
            {"label": "factory-scheduler-alias-through-handler-wrapper",
             "site_rvas": ["0xb2176d", "0xb218a9", "0xb218ad", "0xb21b5b", "0xb21b5f", "0xb21be6",
                           "0xb21f7c", "0xb21f83", "0xb220e5", "0xb22157", "0xb221e4", "0x66081a",
                           "0x660821", "0x660fd6"], "wrapper_entry_stack_offset": "0x98",
             "handler_entry_stack_offset": "0x98", "scope": "normal-construction-argument-alias"},
            {"label": "three-handler-groups-share-the-passed-scheduler",
             "site_rvas": ["0x660fd6", "0x660ff2", "0x660ff5", "0x661013", "0x66111c", "0x66111f",
                           "0x66117f", "0x661198", "0x6611ad", "0x6611c0", "0x4a5b4e", "0x4a5b58",
                           "0x6618b7", "0x6618ba", "0x6618d9", "0x44e0", "0x45b3", "0x45b6",
                           "0xf98b9d"], "handler_group_offsets": ["0x458", "0x468"],
             "handler_manager_offset": "0x460", "manager_group_offset": "0x80",
             "group_scheduler_offset": "0x18", "proves_exclusive_consumption_or_owner_lifetime": False},
            {"label": "threaded-worker-entry-binding-and-loop",
             "site_rvas": ["0xf6e277", "0xf6e27b", "0xf6e293", "0xf6e2a7", "0xf6e2b2", "0xf6e2b5",
                           "0xf71458", "0xf7149e", "0xf714a2", "0xf714a9", "0xf714bf", "0xf714cb",
                           "0xf7150e", "0xf71516", "0xf7153c"],
             "entry_rva": "0xf71440", "thread_flag_required": 1, "loop_state": 2,
             "scope": "selected-worker-start-and-normal-loop-exit", "proves_login_pool_uses_threaded_worker": False},
            {"label": "sync-worker-entry-zero-id-binding",
             "site_rvas": ["0xf6e7a6", "0xf6e7aa", "0xf6e7b2", "0xf6e7bd", "0xf6e7c8", "0xf6e7de",
                           "0xf6e7eb"], "nonzero_id_path": "tail-call-without-rebinding",
             "zero_id_path": "store-current-thread-id-and-tls-worker-then-tail-call",
             "scope": "this-wrapper-only", "proves_global_owner_enforcement": False},
            {"label": "nonowner-group-wait-uses-tls-worker",
             "site_rvas": ["0xf9ad3b", "0xf9ad3f", "0xf9ad42", "0xf9ad49", "0xf9ad5f", "0xf6ec73",
                           "0xf9ad67", "0xf9ad69", "0xf9ad6d", "0xf9ae10", "0xf9b3aa", "0xf9b3b4",
                           "0xf9b3bf", "0xf9b3c9"], "tls_worker_offset": "0xc60",
             "scope": "scheduler-owner-mismatch-with-existing-tls-worker",
             "resolver_name_verified": False, "proves_login_task_reachability": False},
            {"label": "worker-options-select-associated-pool",
             "site_rvas": ["0xf6ec38", "0xf6ec3f", "0xf6ec45", "0xf6ec49", "0xf6ec4f", "0xf6ec51",
                           "0xf714ce", "0xf714d5", "0xf714dc", "0xf714e3", "0xf714e9", "0xf714eb"],
             "worker_pool_offset": "0x128", "options_pool_offset": "0x0",
             "mode_source": "worker-virtual-slot-8-xor-1", "proves_captured_owner_lifetime": False},
            {"label": "executor-option-pool-then-local-queue",
             "site_rvas": ["0xf6ecbb", "0xf6ecc8", "0xf6ead9", "0xf6eae2", "0xf6eb44", "0xf6eb4a",
                           "0xf9d99d", "0xf9d9d4", "0xf9d9e5", "0xf6eb56", "0xf6eb73", "0xf6eb7f"],
             "pool_queue_offset": "0x138", "worker_queue_offset": "0x138",
             "fallback_condition": "pool-selection-returned-null-task-pointer", "scope": "selected-queue-argument-flow",
             "proves_global_consumer_exclusivity": False},
            {"label": "eligible-nonasync-task-selects-last-worker",
             "site_rvas": ["0xf9d0c9", "0xf9c223", "0xf9c22a", "0xf9c22c", "0xf9c230", "0xf9c239",
                           "0xf9c240", "0xf9c3d3", "0xf9c3d7", "0xf9c3df", "0xf9c3ec", "0xf9c3f4"],
             "conditions": ["eligibility-predicate-returned-true", "pool-byte-0x18-is-zero", "task-async-byte-is-zero"],
             "worker_source": "pool-worker-vector-end-minus-one", "proves_no_later_pool_mutation": False},
            {"label": "drain-callbacks-dispatch-to-task-cancel-slot",
             "site_rvas": ["0xf990cc", "0xf990d3", "0xf990db", "0xf990e9", "0xf990f2", "0xf99179",
                           "0xf9917d", "0xf9918a", "0xf9a79a", "0xf9a79e", "0xf9a7ae", "0xf9a7b5",
                           "0xfbba60", "0xfbba63", "0xfbba66", "0xfbba6a", "0xfbba71"],
             "callback_tables": ["0x79f0810", "0x79f0840"], "task_virtual_slot": "0x8",
             "login_task_cancel_entry": "0x4bb970", "running_cancel_state": 3,
             "proves_cancel_waits_for_body_exit": False},
            {"label": "enumeration-retains-task-pair-across-unlocked-callback",
             "site_rvas": ["0xf9a621", "0xf9a63e", "0xf9a645", "0xf9a694", "0xf9a6ab", "0xf9a754",
                           "0xf9a759", "0xf9a75d", "0xf9a768", "0xf9a774", "0xf9a792", "0xf9a796",
                           "0xf9a7b5", "0xf9a7c4", "0xf9a820", "0xf9a83b", "0xf9a85a", "0xf9a8aa"],
             "retention": "increment-nonnull-task-control-block-before-call-release-after-call",
             "scope": "selected-normal-enumeration-iteration", "proves_raw_capture_owner_retention": False},
            {"label": "current-task-head-with-null-next-can-detach",
             "site_rvas": ["0xf99110", "0xf6c7e3", "0xf99115", "0xf9911c", "0xf9911f", "0xf99124",
                           "0xb623a", "0xb6248", "0xf99129", "0xf99170", "0xf99173", "0xf99278",
                           "0xf99288", "0xf99297", "0xf99218", "0xf9921b"],
             "conditions": ["observed-current-tls-task-equals-head", "observed-next-task-pointer-is-null"],
             "tls_offset": "0xc58", "next_pair_offset": "0x20", "proves_all_bodies_exited": False},
            {"label": "group-state-two-skips-fresh-body-dispatch",
             "site_rvas": ["0xf990c6", "0x4bbae3", "0xf6cb20", "0xf6cb27", "0xd023c0", "0x4bbae8",
                           "0x4bbaf3", "0x4bbaf6", "0x4bbbc7", "0x4bbbd0", "0x4bbbd3", "0x4bbbd9",
                           "0x4bbbde"], "group_state": 2, "state_event": 4, "run_return": 2,
             "scope": "run-reaching-this-group-state-check", "proves_already_running_body_stopped": False},
            {"label": "sentinel-owner-static-state-and-completion",
             "object_rva": "0x99c4f30", "table_rva": "0x79eefa0",
             "state_slot_rva": "0x79eefc8", "state_value": 0,
             "completion_slot_rva": "0x79eefd8", "completion_target_rva": "0xb520",
             "completion_body": "ret-only", "scope": "fixed-image-object-and-table",
             "proves_manager_or_handler_retention": False},
            {"label": "selected-enumerator-cancel-cxx-unwind",
             "protected_call_rva": "0xf9a7b5", "func_info_rva": "0x83c1980", "states": [3, 2, -1],
             "action_rvas": ["0xf9aa60", "0xf9aab0"],
             "site_rvas": ["0xf9aa7c", "0xf9aa80", "0xf9aa85", "0xf9aa89", "0xf9ab24", "0xf9ab27",
                           "0xf9ab38", "0xf9ab3f", "0xf9ab4a", "0xf9aaec"],
             "sequence": ["release-temporary-task-pair", "attempt-saved-guard-relock", "dispose-callback"],
             "scope": "selected-cxx-unwind-actions", "proves_relock_always_succeeds": False,
             "proves_all_cleanup_paths": False},
            {"label": "selected-drain-enumeration-call-cxx-unwind",
             "protected_call_rvas": ["0xf990e9", "0xf9918a"], "func_info_rva": "0x83c14c8",
             "states": [2, 1, -1], "action_rvas": ["0xf993c0", "0xf99400"],
             "sequence": ["conditionally-unlock-owned-guard", "dispose-drain-callback"],
             "scope": "selected-cxx-unwind-actions", "proves_group_state_restored_on_exception": False,
             "proves_raw_owner_retention": False},
            {"label": "verdict-task-service-guard-is-separate-from-raw-manager",
             "site_rvas": ["0x4bca8e", "0x4bcaa4", "0x4bcaaa", "0x4bcabe", "0x4bcaca", "0x4bcacf",
                           "0x4bcae3", "0x4bcae7", "0x4bcaee", "0x4bcbd9", "0x4bcbf9", "0x4bcc01",
                           "0x4bcc0d", "0x4bcc15"],
             "manager_source": "callable-capture-plus-8", "manager_post_call_field": "0x48",
             "service_globals": {"validity_pointer": "0x9ae1f10", "control_block": "0x9ae1f18",
                                 "object_pointer": "0x9ae1f20"},
             "service_virtual_slot": "0x118", "scope": "service-valid-branch-after-completion-return",
             "proves_manager_validity_or_retention": False, "proves_live_service_target_identity": False},
            {"label": "completion-retains-raw-manager-alias-across-external-calls",
             "site_rvas": ["0x4a747a", "0x4a756a", "0x4a757b", "0x4a77ec", "0x4a782e", "0x4a78ef",
                           "0x4a7915", "0x4a797e", "0x4a798b", "0x4a79ce", "0x4a7a02", "0x4a7adb",
                           "0x4a7636"],
             "result_virtual_slots": ["0x8", "0x20"], "later_manager_fields": ["0xc0", "0x90", "0x98"],
             "service_return_later_manager_field": "0x40", "scope": "selected-returning-result-or-service-paths",
             "proves_owner_retention_or_actual_reentrant_destruction": False},
            {"label": "final-snh-closure-fixed-arguments-and-return-only-tail",
             "site_rvas": ["0x6a928d", "0x6a929f", "0x6a9309", "0x6a935b", "0x6a93a2", "0x6a93a6",
                           "0x6a93c3", "0x6a93c8", "0x6a93cc", "0x6a93cf", "0x6a93d2", "0x6a93d8",
                           "0x6a93df", "0x6a93e0", "0x6a93e1", "0x6a93e2"],
             "request_variant_tag": 0, "subclient_argument": 0,
             "scope": "this-closure-normal-call-and-return", "proves_callee_or_raw_snh_lifetime": False},
            {"label": "closure-arguments-exclude-generic-final-verdict-owner-reuse",
             "site_rvas": ["0x67716a", "0x677171", "0x67718e", "0x67719e", "0x6771a5", "0x6771d8",
                           "0x6771dd", "0x6771e0", "0x67732b", "0x67736f", "0x677371"],
             "subclient_stack_alias": "caller-rsp-plus-0x20-to-callee-rbp-plus-0x90",
             "excluded_for_this_closure": ["tag-one-path-at-0x67720c", "nonzero-subclient-path-at-0x677373"],
             "scope": "fixed-arguments-with-normal-callee-return", "proves_other_callees_nonreentrant": False},
        ],
        "limitations": ["does-not-prove-p1001-support", "does-not-prove-runtime-branch",
                        "resolver-identities-not-measured-by-this-offline-command",
                        "execution-thread-identity-and-global-consumer-exclusivity-unverified",
                        "unselected-exception-cleanup-and-predecessor-chains-unverified",
                        "manager-and-handler-lifetime-unverified", "cancel-vs-concurrent-body-order-unverified",
                        "reentrant-owner-destruction-unverified", "import-declarations-not-runtime-address-attestation",
                        "normal-publication-order-does-not-prove-unique-publisher",
                        "current-task-tls-scope-does-not-retain-raw-owners",
                        "cpp-unwind-boundary-is-not-a-universal-fault-or-seh-guarantee",
                        "normal-thread-transfers-do-not-prove-exceptional-owner-restoration",
                        "selected-login-construction-binding-does-not-rule-out-runtime-replacement",
                        "initial-worker-does-not-prove-no-later-workers-or-other-consumers",
                        "additional-consumer-entry-does-not-prove-login-task-reachability",
                        "tls-worker-run-options-do-not-retain-manager-or-handler",
                        "drain-current-task-detach-is-not-a-universal-body-join",
                        "sentinel-owner-does-not-retain-raw-login-captures",
                        "service-validity-guard-is-not-manager-validity",
                        "caller-fixed-arguments-do-not-prove-callee-owner-lifetime"],
    }


def verify_image(image, objdump):
    try:
        with Path(image).open("rb") as stream:
            require(0 < stream.seek(0, 2) <= 512 * 1024 * 1024, "invalid_image_size")
            stream.seek(0)
            content = stream.read(512 * 1024 * 1024 + 1)
    except OSError:
        raise EvidenceError("image_read_failed") from None
    require(hashlib.sha256(content).hexdigest().upper() == PINNED_SHA256, "hash_mismatch")
    return verify_evidence(PEImage(content), image, objdump)


class SafeArgumentParser(argparse.ArgumentParser):
    def error(self, message):
        raise EvidenceError("invalid_arguments")


def main(argv=None):
    try:
        parser = SafeArgumentParser(add_help=False, allow_abbrev=False)
        parser.add_argument("--image", required=True)
        parser.add_argument("--objdump", required=True)
        args = parser.parse_args(argv)
        report = verify_image(args.image, args.objdump)
    except EvidenceError as error:
        report = {"status": "error", "code": error.args[0]}
    except (Exception, KeyboardInterrupt):
        report = {"status": "error", "code": "verification_failed"}
    print(json.dumps(report, sort_keys=True, separators=(",", ":")))
    return 0 if report["status"] == "verified" else 2


if __name__ == "__main__":
    sys.exit(main())
