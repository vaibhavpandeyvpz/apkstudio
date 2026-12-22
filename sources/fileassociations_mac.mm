#include "fileassociations.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

void FileAssociations::setMacDefaults(QStringList suffixes, std::function<void(QString)> finished)
{
    if (suffixes.isEmpty()) return finished({});
    if (@available(macOS 12.0, *)) {
        const auto suffix = suffixes.takeFirst();
        UTType *type = [UTType typeWithFilenameExtension:suffix.toNSString()];
        NSURL *app = NSBundle.mainBundle.bundleURL;
        if (!type || ![type.preferredFilenameExtension.lowercaseString isEqualToString:suffix.toNSString()]
            || ![app.pathExtension isEqualToString:@"app"]) {
            return finished(QObject::tr("Cannot register .%1. Move APK Studio to Applications and try again.").arg(suffix));
        }

        // Wait for each system confirmation before requesting the next type.
        [NSWorkspace.sharedWorkspace setDefaultApplicationAtURL:app
            toOpenContentType:type completionHandler:^(NSError *error) {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (error) {
                        finished(QObject::tr("Could not set the default for .%1. %2")
                            .arg(suffix, QString::fromNSString(error.localizedDescription)));
                    } else {
                        FileAssociations::setMacDefaults(suffixes, finished);
                    }
                });
            }];
    } else {
        finished(QObject::tr("In Finder, select a file and choose Get Info → Open with → APK Studio → Change All."));
    }
}
