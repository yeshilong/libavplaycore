#ifndef AVPLAY_EXPORT_H
#define AVPLAY_EXPORT_H


#  if defined(_WIN32) || defined(__CYGWIN__)
#    if defined(AVPLAYCORE_LIBRARY)
#      define LIBAVPLAYCORE __declspec(dllexport)
#    else
#      define LIBAVPLAYCORE __declspec(dllimport)
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define LIBAVPLAYCORE   __attribute__((visibility("default")))
#  else
#    define LIBAVPLAYER
#  endif



#endif /* AVPLAY_EXPORT_H */
