#pragma once

#include <ibus.h>

G_BEGIN_DECLS

#define CNIME_TYPE_ENGINE (cnime_engine_get_type())
#define CNIME_ENGINE(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST((obj), CNIME_TYPE_ENGINE, CnimeEngine))
#define CNIME_ENGINE_CLASS(klass) \
    (G_TYPE_CHECK_CLASS_CAST((klass), CNIME_TYPE_ENGINE, CnimeEngineClass))
#define CNIME_IS_ENGINE(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE((obj), CNIME_TYPE_ENGINE))

typedef struct _CnimeEngine CnimeEngine;
typedef struct _CnimeEngineClass CnimeEngineClass;

GType cnime_engine_get_type(void);
CnimeEngine* cnime_engine_new(IBusBus* bus, const gchar* engine_name);

G_END_DECLS
