#!/usr/bin/env python3
"""Cross-check the actual C++ pose backend against Python ONNX Runtime on public images."""
import argparse
import json
import math
import os
from pathlib import Path
import subprocess
import cv2
import numpy as np
import onnxruntime as ort

MAPPING = [0,2,5,7,8,11,12,13,14,15,16,23,24,25,26,27,28]


def tensor_for(image):
    h,w=image.shape[:2]; scale=min(640/w,640/h)
    nw,nh=int(math.floor(w*scale+.5)),int(math.floor(h*scale+.5)); px,py=(640-nw)//2,(640-nh)//2
    xx=np.clip((np.arange(nw,dtype=np.float32)+.5)/np.float32(scale)-.5,0,w-1)
    yy=np.clip((np.arange(nh,dtype=np.float32)+.5)/np.float32(scale)-.5,0,h-1)
    x0=xx.astype(np.int32); y0=yy.astype(np.int32); x1=np.minimum(x0+1,w-1); y1=np.minimum(y0+1,h-1)
    fx=(xx-x0).astype(np.float32)[None,:,None]; fy=(yy-y0).astype(np.float32)[:,None,None]
    top=image[y0[:,None],x0].astype(np.float32)+(image[y0[:,None],x1].astype(np.float32)-image[y0[:,None],x0].astype(np.float32))*fx
    bottom=image[y1[:,None],x0].astype(np.float32)+(image[y1[:,None],x1].astype(np.float32)-image[y1[:,None],x0].astype(np.float32))*fx
    pixels=(top+(bottom-top)*fy)[:,:,::-1]/np.float32(255)
    tensor=np.full((1,3,640,640),np.float32(114)/np.float32(255),np.float32)
    tensor[0,:,py:py+nh,px:px+nw]=pixels.transpose(2,0,1)
    return tensor,scale,px,py


def angle(points,a,b,c,w,h):
    if not all(points[i]['confidence']>=.5 for i in [a,b,c]): return None
    p=[np.array([points[i]['x']*w,points[i]['y']*h]) for i in [a,b,c]]
    u,v=p[0]-p[1],p[2]-p[1]
    return math.degrees(math.acos(float(np.clip(np.dot(u,v)/np.linalg.norm(u)/np.linalg.norm(v),-1,1))))


def main():
    root=Path(__file__).resolve().parents[2]
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--probe',type=Path,default=root/'motiondetecter/build-session/pose_probe')
    parser.add_argument('--resources',type=Path,default=root/'output/pose-resources')
    parser.add_argument('--out',type=Path,default=root/'docs/verification/model-runtime')
    args=parser.parse_args(); args.out.mkdir(parents=True,exist_ok=True)
    image=cv2.imread(str(args.resources/'validation/bus.png')); assert image is not None
    cv2.imwrite(str(args.resources/'validation/bus-odd.png'),image[:1079,:801])
    env=dict(os.environ,QT_QPA_PLATFORM='offscreen')
    checks=[]
    for name,folder in [('bus.png','real-image'),('bus-odd.png','odd-image')]:
        picture=args.resources/'validation'/name; output=args.out/folder
        subprocess.run([str(args.probe),'--image',str(picture),'--out',str(output)],env=env,check=True)
        actual=json.loads((output/'pose.json').read_text()); assert actual['backend']=='onnx-yolov8-pose'
        options=ort.SessionOptions(); options.intra_op_num_threads=4
        session=ort.InferenceSession(actual['model'],options,providers=['CPUExecutionProvider'])
        assert session.get_inputs()[0].shape==[1,3,640,640] and session.get_outputs()[0].shape==[1,56,8400]
        image=cv2.imread(str(picture));h,w=image.shape[:2]
        tensor,scale,px,py=tensor_for(image)
        output=session.run(None,{session.get_inputs()[0].name:tensor})[0][0]; best=int(np.argmax(output[4]))
        points={}; deltas=[]
        for i,slot in enumerate(MAPPING):
            x,y,confidence=map(float,output[5+i*3:8+i*3,best])
            point={'x':float(np.clip((x-px)/scale/w,0,1)),'y':float(np.clip((y-py)/scale/h,0,1)),'confidence':confidence}
            points[slot]=point; cpp=actual['pose']['keypoints'][slot]
            deltas.extend(abs(point[k]-cpp[k]) for k in ['x','y','confidence'])
            assert cpp['valid']==(confidence>=.5)
        assert max(deltas)<1e-5 and not actual['blankDetected']
        errors=[]
        for joint,slots in [('leftKnee',(23,25,27)),('rightKnee',(24,26,28))]:
            expected=angle(points,*slots,w,h); value=actual['pose']['anglesDeg'][joint]
            if expected is None: assert value is None
            else: errors.append(abs(value-expected)); assert abs(value-expected)<.02
        checks.append({'image':name,'maxCoordinateConfidenceError':max(deltas),'maxKneeAngleErrorDeg':max(errors),
                       'validKeypoints':actual['validKeypoints'],'blankDetected':actual['blankDetected'],'meanMs':actual['meanMs']})
    # An actual incompatible ONNX graph must fail before any synthetic fallback.
    import onnx
    from onnx import helper,TensorProto
    malformed=args.resources/'validation/wrong-layout.onnx'
    node=helper.make_node('Identity',['input'],['output'])
    graph=helper.make_graph([node],'wrong-layout',[helper.make_tensor_value_info('input',TensorProto.FLOAT,[1,3,640,640])],
                            [helper.make_tensor_value_info('output',TensorProto.FLOAT,[1,3,640,640])])
    model=helper.make_model(graph,opset_imports=[helper.make_opsetid('',17)]);model.ir_version=10;onnx.save(model,str(malformed))
    bad=subprocess.run([str(args.probe),'--model',str(malformed),'--image',str(picture),'--out',str(args.out/'wrong-layout')],env=env,capture_output=True,text=True)
    assert bad.returncode!=0 and '模型布局不匹配' in bad.stderr
    (args.out/'wrong-layout.txt').write_text(bad.stderr)
    summary={'runtimeVersion':ort.__version__,'checks':checks,'wrongLayoutRejected':True,
        'notes':'Public still images; the reference checks implementation consistency, not ground-truth accuracy or live motion.'}
    (args.out/'independent-check.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2)+'\n')
    print(json.dumps(summary,ensure_ascii=False,indent=2))


if __name__=='__main__': main()
