#include "../HoYoShadeExternalState.h"

using HoYoShade::ExternalState::Detail::OpenQueries;

static_assert([] {
    OpenQueries queries;
    return queries.End(D3D12_QUERY_TYPE_TIMESTAMP) && !queries.Active() &&
        queries.Begin(D3D12_QUERY_TYPE_OCCLUSION) && queries.Active() &&
        queries.End(D3D12_QUERY_TYPE_TIMESTAMP) && queries.Active() &&
        queries.Begin(D3D12_QUERY_TYPE_PIPELINE_STATISTICS) && queries.Active() &&
        queries.End(D3D12_QUERY_TYPE_OCCLUSION) && queries.Active() &&
        queries.End(D3D12_QUERY_TYPE_TIMESTAMP) && queries.Active() &&
        queries.End(D3D12_QUERY_TYPE_PIPELINE_STATISTICS) && !queries.Active();
}(), "An end-only timestamp must not close an active query");

static_assert([] {
    OpenQueries queries;
    if (queries.End(D3D12_QUERY_TYPE_OCCLUSION) || queries.Begin(D3D12_QUERY_TYPE_TIMESTAMP) ||
        !queries.Begin(D3D12_QUERY_TYPE_OCCLUSION) || !queries.Active())
        return false;
    queries = {};
    return !queries.Active();
}(), "Reject invalid operations and start fresh after a command list reset");

int main()
{
}
