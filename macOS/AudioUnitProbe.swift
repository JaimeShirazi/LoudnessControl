import AppKit
import AVFoundation
import CoreAudioKit

func fourCC(_ value: String) -> UInt32 {
    value.utf8.reduce(0) { ($0 << 8) | UInt32($1) }
}

func propertyStatus(_ unit: AudioUnit, _ property: AudioUnitPropertyID) -> OSStatus {
    var size: UInt32 = 0
    return AudioUnitGetPropertyInfo(unit, property, kAudioUnitScope_Global, 0, &size, nil)
}

func probe(_ description: AudioComponentDescription, mode: String,
           options: AudioComponentInstantiationOptions) -> Bool {
    var passed: Bool?
    AVAudioUnit.instantiate(with: description, options: options) { instance, error in
        DispatchQueue.main.async {
            guard let instance = instance else {
                print("[\(mode)] Instantiation failed: \(error?.localizedDescription ?? "unknown error")")
                passed = false
                return
            }
            print("[\(mode)] CocoaUI status: \(propertyStatus(instance.audioUnit, kAudioUnitProperty_CocoaUI))")
            print("[\(mode)] RequestViewController status: \(propertyStatus(instance.audioUnit, kAudioUnitProperty_RequestViewController))")

            let unit = instance.auAudioUnit
            print("[\(mode)] \(type(of: unit)), providesUserInterface: \(unit.providesUserInterface)")
            unit.requestViewController { controller in
                DispatchQueue.main.async {
                    defer { withExtendedLifetime(instance) {} }
                    guard let controller = controller else {
                        print("[\(mode)] No custom view controller returned")
                        passed = false
                        return
                    }
                    let size = controller.view.bounds.size
                    let preferred = controller.preferredContentSize
                    print("[\(mode)] \(type(of: controller)), bounds: \(size), preferred: \(preferred)")
                    // A non-empty proxy can still be the 1 × 1 placeholder returned by a failed AUv2 bridge.
                    let usableSize = size.width > 1 && size.height > 1 && size.width.isFinite && size.height.isFinite
                    passed = unit.providesUserInterface && usableSize
                    print("[\(mode)] Custom view retrieval: \(passed == true ? "PASS" : "FAIL")")
                }
            }
        }
    }

    let deadline = Date().addingTimeInterval(10)
    while passed == nil && Date() < deadline {
        RunLoop.main.run(until: Date().addingTimeInterval(0.05))
    }
    if passed == nil { print("[\(mode)] Timed out waiting for the Audio Unit view") }
    return passed == true
}

let args = CommandLine.arguments
guard args.count == 2, args[1].utf8.count == 4 else {
    fputs("Supply an Audio Unit subtype FourCC.\n", stderr)
    exit(2)
}

_ = NSApplication.shared
var description = AudioComponentDescription(componentType: fourCC("aufx"), componentSubType: fourCC(args[1]),
                                            componentManufacturer: fourCC("Jsap"), componentFlags: 0, componentFlagsMask: 0)
guard let component = AudioComponentFindNext(nil, &description) else {
    fputs("Loudness Control Audio Unit is missing from the registry.\n", stderr)
    exit(1)
}
var registered = AudioComponentDescription()
guard AudioComponentGetDescription(component, &registered) == noErr else { exit(1) }
guard AudioComponentFindNext(component, &description) == nil else {
    fputs("Multiple components share this identity. Resolve the duplicate registration before probing.\n", stderr)
    exit(1)
}
let isAUv3 = AudioComponentFlags(rawValue: registered.componentFlags).contains(.isV3AudioUnit)
print("Registered implementation: \(isAUv3 ? "AUv3" : "AUv2")")
let inProcess = isAUv3 || probe(description, mode: "in-process", options: .loadInProcess)
let outOfProcess = probe(description, mode: "out-of-process", options: .loadOutOfProcess)
exit(inProcess && outOfProcess ? 0 : 1)
