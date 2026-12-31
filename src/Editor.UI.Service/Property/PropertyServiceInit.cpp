/**/

#include "PropertyServiceInit.hpp"

/**/

#include "PropertyService.hpp"
#include "Init/CameraProperties.hpp"
#include "Init/GeometryProperties.hpp"
#include "Init/LightProperties.hpp"
#include "Init/PhysicsProperties.hpp"
#include "Init/TransformProperties.hpp"

import Engine.Common;

namespace hg::editor::ui::service {
	void initPropertyService(ref<PropertyService> service_) {
		registerTransformProperties(service_);
		registerCameraProperties(service_);
		registerLightProperties(service_);
		registerGeometryProperties(service_);
		registerPhysicsProperties(service_);
	}
}
