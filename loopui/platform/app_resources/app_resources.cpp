#include "loopui/pch.h"
#include "loopui/platform/app_resources/app_resources.h"
#include "loopui/platform/app_resources/app_resources_internal.h"

namespace AppResources
{
    namespace
    {
        constexpr u32 c_maxResourceNameLength = 1024;

        bool IsPortableNameCharacter(SChar value)
        {
            return (value >= u'a' && value <= u'z') || (value >= u'A' && value <= u'Z') || (value >= u'0' && value <= u'9') || value == u'.'
                   || value == u'_' || value == u'-';
        }

        bool IsCanonicalPath(const SChar* path)
        {
            if (!path || !*path) return false;

            u32 segmentStart = 0;
            u32 length = 0;
            for (; path[length]; length++)
            {
                if (length == c_maxResourceNameLength) return false;

                SChar value = path[length];
                if (value == u'/')
                {
                    u32 segmentLength = length - segmentStart;
                    if (segmentLength == 0 || (segmentLength == 1 && path[segmentStart] == u'.')
                        || (segmentLength == 2 && path[segmentStart] == u'.' && path[segmentStart + 1] == u'.'))
                    {
                        return false;
                    }
                    segmentStart = length + 1;
                    continue;
                }

                if (!IsPortableNameCharacter(value)) return false;
            }

            u32 finalSegmentLength = length - segmentStart;
            return finalSegmentLength > 0 && !(finalSegmentLength == 1 && path[segmentStart] == u'.')
                   && !(finalSegmentLength == 2 && path[segmentStart] == u'.' && path[segmentStart + 1] == u'.');
        }
    }

    OpenResult Open(const SChar* relativePath)
    {
        OpenResult result = {};
        if (!relativePath)
        {
            result.Error = Error::InvalidArgument;
            return result;
        }

        if (!IsCanonicalPath(relativePath))
        {
            result.Error = Error::InvalidPath;
            return result;
        }

        result.Error = Internal::OpenCanonical(relativePath, &result.Resource);
        if (result.Error == Error::None && (!result.Resource.Data || result.Resource.Size == 0))
        {
            bool empty = result.Resource.Size == 0;
            Internal::CloseBackend(&result.Resource);
            result.Error = empty ? Error::Empty : Error::OpenFailed;
        }

        if (result.Error != Error::None)
        {
            result.Resource = {};
        }
        return result;
    }

    void Close(View* resource)
    {
        if (!resource) return;
        Internal::CloseBackend(resource);
        *resource = {};
    }
}
