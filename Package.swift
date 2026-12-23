// swift-tools-version: 6.0

import PackageDescription

let package = Package(
    name: "librtp",
    platforms: [.macOS(.v13), .iOS(.v16)],
    products: [
        .library(name: "CRTP", targets: ["CRTP"])
    ],
    targets: [
        .target(
            name: "CRTP",
            path: ".",
            sources: ["src"],
            publicHeadersPath: "include"
        )
    ]
)
