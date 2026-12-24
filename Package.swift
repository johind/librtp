// swift-tools-version: 6.0

import PackageDescription

let package = Package(
    name: "librtp",
    products: [
        .library(name: "CRTP", targets: ["CRTP"])
    ],
    targets: [
        .target(
            name: "CRTP",
            path: ".",
            sources: ["src"],
            publicHeadersPath: "include"
        ),
        .testTarget(name: "CRTPTests", dependencies: ["CRTP"], path: "tests/swift"),
    ]
)
