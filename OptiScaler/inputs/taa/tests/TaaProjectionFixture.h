#pragma once
#include <array>
#include <cmath>
namespace taa::test {
inline std::array<float,148> ProjectionConstants(unsigned width,unsigned height,float x=.25f,float y=-.125f) {
    std::array<float,148> cb{};cb[16]=float(width);cb[17]=float(height);
    cb[40]=.5f;cb[45]=-.3125f;cb[51]=10;cb[54]=-1;cb[55]=.0001f;
    cb[52]=-2*x/float(width)*cb[40];cb[53]=2*y/float(height)*cb[45];
    cb[72]=2;cb[77]=-3.2f;cb[82]=.00001f;cb[83]=-1;cb[86]=.1f;
    for(unsigned i=0;i<16;++i)cb[56+i]=cb[72+i];
    return cb;
}
// Independent analytic camera/inverse, rounded only at the game CB boundary.
// Exercises float32 cancellation without constructing a product that has
// already lost the world translation or the reverse-Z near plane.
inline std::array<float,552> PackedProjectionConstants(unsigned width,unsigned height,
    std::array<double,3> eye={100,50,100},double yaw=.37,double pitch=.21,
    double nearPlane=.03,double farPlane=5033.195,double x=.25,double y=-.125,double fovScale=1) {
    std::array<float,552> cb{};
    const double sx=1.545455933*fovScale,sy=-2.472729445*fovScale;
    const double a=-nearPlane/(farPlane-nearPlane),b=nearPlane*farPlane/(farPlane-nearPlane);
    const std::array<double,3> right{std::cos(yaw),0,-std::sin(yaw)},
        up{-std::sin(yaw)*std::sin(pitch),std::cos(pitch),-std::cos(yaw)*std::sin(pitch)},
        forward{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
    std::array<std::array<double,4>,4> current{},inverse{};
    for(unsigned i=0;i<3;++i) {
        current[i]={right[i]*sx,up[i]*sy,forward[i]*a,forward[i]};
        for(unsigned j=0;j<4;++j)current[3][j]-=eye[i]*current[i][j];
        inverse[0][i]=right[i]/sx;inverse[1][i]=up[i]/sy;inverse[2][i]=eye[i]/b;
        inverse[3][i]=-2*x/width*right[i]/sx+2*y/height*up[i]/sy+forward[i]-a*eye[i]/b;
    }
    current[3][2]+=b;inverse[2][3]=1/b;inverse[3][3]=-a/b;
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j) {
        cb[(110+i)*4+j]=cb[(118+i)*4+j]=float(current[i][j]);
        cb[(134+i)*4+j]=float(inverse[i][j]);
    }
    return cb;
}
}
