#include "ICameraSource.h"
#import <AVFoundation/AVFoundation.h>

namespace camera {
QList<DeviceInfo> macCameraDevices() {
    QList<DeviceInfo> result;
    @autoreleasepool {
        // OpenCV's AVFoundation backend uses this same device enumeration order.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray<AVCaptureDevice *> *devices = [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo];
#pragma clang diagnostic pop
        int index = 0;
        for (AVCaptureDevice *device in devices)
            result.append(DeviceInfo{QString("usb:%1").arg(index++),
                                     QString::fromNSString(device.localizedName), "USB"});
    }
    return result;
}
}
