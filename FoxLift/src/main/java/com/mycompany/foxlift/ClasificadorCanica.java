package com.mycompany.foxlift;

import com.fazecast.jSerialComm.SerialPort;
import java.io.BufferedReader;
import java.io.File;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.function.Consumer;
import org.neuroph.core.NeuralNetwork;
import org.neuroph.core.data.DataSet;
import org.neuroph.nnet.MultiLayerPerceptron;
import org.neuroph.nnet.learning.MomentumBackpropagation;
import org.neuroph.util.TransferFunctionType;

public class ClasificadorCanica implements AutoCloseable {

    public enum DecisionElemento {
        CANICA,
        PARED,
        APROXIMAR,
        BUSCAR
    }

    @FunctionalInterface
    public interface DecisionListener {
        void onDecision(DecisionElemento decision, CaracteristicasObjeto caracteristicas, double distanciaCm, String lineaOrigen);
    }

    private static final String ARCHIVO_RED = "red_canicas.nnet";

    // Rangos esperados para normalizar entradas a [0, 1]
    private static final double MIN_DIAMETRO = 3.0;
    private static final double MAX_DIAMETRO = 35.0;

    private static final double MIN_PESO = 0.5;
    private static final double MAX_PESO = 25.0;

    private static final double MIN_REDONDEZ = 0.0;
    private static final double MAX_REDONDEZ = 1.0;

    private static final double MIN_DENSIDAD = 0.0;
    private static final double MAX_DENSIDAD = 2.0;

    // Umbrales alineados con el sketch de Arduino (alcance 34 cm, captura/freno 4 a 9 cm)
    private static final double DISTANCIA_CAPTURA_MIN_CM = 4.0;
    private static final double DISTANCIA_CAPTURA_MAX_CM = 9.0;
    private static final double UMBRAL_OBJETO_CERCANO_CM = 34.0;
    private static final double UMBRAL_PARED_SECTOR_CM   = 34.0;
    private static final double UMBRAL_CONFIANZA_MINIMA  = 0.55;
    private static final long   COOLDOWN_COMANDO_MS      = 500L;

    private NeuralNetwork<?> redNeuronal;
    private SerialPort puertoSerial;
    private OutputStream salidaSerial;
    private volatile boolean escuchando = false;
    private volatile boolean modoAutonomoActivo = false;
    private Thread hiloLectura;

    private DecisionListener decisionListener;
    private Consumer<String> lineaListener;
    private Consumer<String> enviadorExterno;

    private DecisionElemento ultimaDecisionEnviada = null;
    private long ultimoEnvioComandoMs = 0L;

    public ClasificadorCanica() {
        inicializarRed();
    }

    public void setDecisionListener(DecisionListener listener) {
        this.decisionListener = listener;
    }

    public void setLineaListener(Consumer<String> listener) {
        this.lineaListener = listener;
    }

    public void setEnviadorComando(Consumer<String> enviadorExterno) {
        this.enviadorExterno = enviadorExterno;
    }

    // =====================================================
    // CONTROL DESDE INTERFAZ SERVIDOR (IDEMPOTENTE)
    // =====================================================

    public synchronized void activarModoAutonomo() {
        if (modoAutonomoActivo) {
            return;
        }
        modoAutonomoActivo = true;
        ultimaDecisionEnviada = null;
        enviarComandoArduino("A");
        enviarComandoArduino("CMD:JAVA_AUTONOMO_ON");
    }

    public synchronized void desactivarModoAutonomo() {
        if (!modoAutonomoActivo) {
            return;
        }
        modoAutonomoActivo = false;
        ultimaDecisionEnviada = null;
        enviarComandoArduino("CMD:JAVA_AUTONOMO_OFF");
        enviarComandoArduino("M");
    }

    public boolean isModoAutonomoActivo() {
        return modoAutonomoActivo;
    }

    public DecisionElemento evaluarYEnviarOrden(CaracteristicasObjeto caracteristicas, double distanciaCm) {
        DecisionElemento decision = resolverDecisionDesdeCaracteristicas(caracteristicas, distanciaCm);
        aplicarAccionParaDecision(decision, distanciaCm);
        if (decisionListener != null) {
            decisionListener.onDecision(decision, caracteristicas, distanciaCm, "INTERFAZ_SERVIDOR");
        }
        return decision;
    }

    // =====================================================
    // CONEXION SERIAL CON ARDUINO (jSerialComm)
    // =====================================================

    public synchronized boolean conectarArduino(String nombrePuerto, int baudRate) {
        desconectarArduino();

        SerialPort elegido = null;
        for (SerialPort p : SerialPort.getCommPorts()) {
            if (nombrePuerto != null && !nombrePuerto.isBlank()) {
                if (p.getSystemPortName().equalsIgnoreCase(nombrePuerto)
                        || p.getDescriptivePortName().toLowerCase(Locale.ROOT).contains(nombrePuerto.toLowerCase(Locale.ROOT))) {
                    elegido = p;
                    break;
                }
            }
        }

        if (elegido == null) {
            SerialPort[] disponibles = SerialPort.getCommPorts();
            if (disponibles.length > 0) {
                elegido = disponibles[0];
            }
        }

        if (elegido == null) {
            System.err.println("No se encontraron puertos serie disponibles para conectar con Arduino.");
            return false;
        }

        elegido.setBaudRate(baudRate > 0 ? baudRate : 9600);
        elegido.setNumDataBits(8);
        elegido.setNumStopBits(SerialPort.ONE_STOP_BIT);
        elegido.setParity(SerialPort.NO_PARITY);
        elegido.setComPortTimeouts(SerialPort.TIMEOUT_READ_SEMI_BLOCKING, 1000, 0);

        if (!elegido.openPort()) {
            System.err.println("No se pudo abrir el puerto: " + elegido.getSystemPortName());
            return false;
        }

        this.puertoSerial = elegido;
        this.salidaSerial = elegido.getOutputStream();
        this.escuchando = true;
        this.modoAutonomoActivo = false;

        this.hiloLectura = new Thread(this::bucleEscuchaArduino, "Arduino-Clasificador-Listener");
        this.hiloLectura.setDaemon(true);
        this.hiloLectura.start();

        System.out.println("Conectado a Arduino en " + elegido.getSystemPortName() + " @ " + elegido.getBaudRate());
        return true;
    }

    public synchronized void enviarComandoArduino(String comando) {
        if (comando == null || comando.isBlank()) {
            return;
        }
        if (enviadorExterno != null) {
            enviadorExterno.accept(comando);
            return;
        }
        if (puertoSerial == null || !puertoSerial.isOpen() || salidaSerial == null) {
            return;
        }
        try {
            String payload = comando.endsWith("\n") ? comando : comando + "\n";
            salidaSerial.write(payload.getBytes(StandardCharsets.UTF_8));
            salidaSerial.flush();
        } catch (Exception e) {
            System.err.println("Error enviando comando a Arduino: " + e.getMessage());
        }
    }

    public synchronized void desconectarArduino() {
        escuchando = false;
        modoAutonomoActivo = false;
        if (hiloLectura != null && hiloLectura.isAlive()) {
            hiloLectura.interrupt();
        }
        try {
            if (salidaSerial != null) {
                salidaSerial.close();
            }
        } catch (Exception ignored) {
        }
        salidaSerial = null;

        if (puertoSerial != null && puertoSerial.isOpen()) {
            puertoSerial.closePort();
        }
        puertoSerial = null;
    }

    @Override
    public void close() {
        desconectarArduino();
    }

    private void bucleEscuchaArduino() {
        try (BufferedReader reader = new BufferedReader(
                new InputStreamReader(puertoSerial.getInputStream(), StandardCharsets.UTF_8))) {
            String linea;
            while (escuchando && (linea = reader.readLine()) != null) {
                procesarLineaArduino(linea.trim());
            }
        } catch (Exception e) {
            if (escuchando) {
                System.err.println("Lectura serie interrumpida: " + e.getMessage());
            }
        }
    }

    // =====================================================
    // DECISION DE CANICA VS PARED / NO CANICA
    // =====================================================

    public DecisionElemento procesarLineaArduino(String linea) {
        if (linea == null || linea.isEmpty()) {
            return DecisionElemento.BUSCAR;
        }

        if (lineaListener != null) {
            lineaListener.accept(linea);
        }

        if (linea.startsWith("MODO_MANUAL_ON") || linea.startsWith("JAVA_AUTONOMO_OFF")) {
            modoAutonomoActivo = false;
            return DecisionElemento.BUSCAR;
        }

        if (linea.startsWith("MODO_AUTONOMO_ON") || linea.startsWith("JAVA_AUTONOMO_ON")) {
            modoAutonomoActivo = true;
            return DecisionElemento.BUSCAR;
        }
        if (linea.startsWith("REGISTRO;") || linea.startsWith("EVENTO;CAPTURA;")) {
            synchronized (this) {
                ultimaDecisionEnviada = null;
            }
            return DecisionElemento.BUSCAR;
        }

        if (linea.startsWith("ANALISIS;")) {
            double izq = extraerValorDouble(linea, "IZQ", -1.0);
            double cen = extraerValorDouble(linea, "CEN", -1.0);
            double der = extraerValorDouble(linea, "DER", -1.0);

            CaracteristicasObjeto muestra = construirCaracteristicasDesdeBarrido(izq, cen, der);
            double distRef = obtenerDistanciaReferenciaBarrido(izq, cen, der);
            DecisionElemento decision = decidirDesdeBarrido(izq, cen, der, muestra);
            aplicarAccionParaDecision(decision, distRef);

            if (decisionListener != null) {
                decisionListener.onDecision(decision, muestra, distRef, linea);
            }
            return decision;
        }

        if (linea.startsWith("TELEMETRIA;") && (linea.contains("ELEMENTO_DETECTADO") || linea.contains("FRENO_GARRA_Y_CAPTURA"))) {
            double s1 = extraerValorDouble(linea, "S1", -1.0);
            if (s1 > 0 && s1 <= UMBRAL_OBJETO_CERCANO_CM) {
                boolean enRangoCaptura = s1 >= DISTANCIA_CAPTURA_MIN_CM && s1 <= DISTANCIA_CAPTURA_MAX_CM;
                CaracteristicasObjeto muestra = enRangoCaptura
                        ? CaracteristicasObjeto.canicaReferencia()
                        : CaracteristicasObjeto.obstaculoNoCanicaReferencia();

                DecisionElemento decision = resolverDecisionDesdeCaracteristicas(muestra, s1);
                aplicarAccionParaDecision(decision, s1);

                if (decisionListener != null) {
                    decisionListener.onDecision(decision, muestra, s1, linea);
                }
                return decision;
            }
        }

        return DecisionElemento.BUSCAR;
    }

    private double obtenerDistanciaReferenciaBarrido(double distIzq, double distCen, double distDer) {
        if (distCen > 0 && distCen <= UMBRAL_PARED_SECTOR_CM) return distCen;
        if (distIzq > 0 && distIzq <= UMBRAL_PARED_SECTOR_CM) return distIzq;
        if (distDer > 0 && distDer <= UMBRAL_PARED_SECTOR_CM) return distDer;
        return -1.0;
    }

    private CaracteristicasObjeto construirCaracteristicasDesdeBarrido(double distIzq, double distCen, double distDer) {
        int sectoresOcupados = ((distIzq > 0 && distIzq <= UMBRAL_PARED_SECTOR_CM) ? 1 : 0)
                + ((distCen > 0 && distCen <= UMBRAL_PARED_SECTOR_CM) ? 1 : 0)
                + ((distDer > 0 && distDer <= UMBRAL_PARED_SECTOR_CM) ? 1 : 0);

        if (sectoresOcupados == 1) {
            return CaracteristicasObjeto.canicaReferencia();
        }
        return CaracteristicasObjeto.obstaculoNoCanicaReferencia();
    }

    public DecisionElemento decidirDesdeBarrido(double distIzq, double distCen, double distDer) {
        return decidirDesdeBarrido(distIzq, distCen, distDer, construirCaracteristicasDesdeBarrido(distIzq, distCen, distDer));
    }

    private DecisionElemento decidirDesdeBarrido(double distIzq, double distCen, double distDer, CaracteristicasObjeto muestra) {
        boolean cercaIzq = distIzq > 0 && distIzq <= UMBRAL_PARED_SECTOR_CM;
        boolean cercaCen = distCen > 0 && distCen <= UMBRAL_PARED_SECTOR_CM;
        boolean cercaDer = distDer > 0 && distDer <= UMBRAL_PARED_SECTOR_CM;

        int sectoresCerca = (cercaIzq ? 1 : 0) + (cercaCen ? 1 : 0) + (cercaDer ? 1 : 0);

        if (sectoresCerca >= 3) {
            return DecisionElemento.PARED;
        }
        if (sectoresCerca == 2) {
            if ((cercaIzq && cercaCen && Math.abs(distIzq - distCen) <= 12.0)
                    || (cercaCen && cercaDer && Math.abs(distCen - distDer) <= 12.0)
                    || (cercaIzq && cercaDer && Math.abs(distIzq - distDer) <= 12.0)) {
                return DecisionElemento.PARED;
            }
        }

        double distReferencia = obtenerDistanciaReferenciaBarrido(distIzq, distCen, distDer);
        if (distReferencia <= 0) {
            return DecisionElemento.BUSCAR;
        }

        return resolverDecisionDesdeCaracteristicas(muestra, distReferencia);
    }

    private DecisionElemento resolverDecisionDesdeCaracteristicas(CaracteristicasObjeto muestra, double distanciaCm) {
        if (muestra == null || distanciaCm <= 0) {
            return DecisionElemento.BUSCAR;
        }

        String etiqueta = clasificar(muestra);
        if ("CANICA".equals(etiqueta)) {
            if (distanciaCm >= DISTANCIA_CAPTURA_MIN_CM && distanciaCm <= DISTANCIA_CAPTURA_MAX_CM) {
                return DecisionElemento.CANICA;
            }
            if (distanciaCm > DISTANCIA_CAPTURA_MAX_CM && distanciaCm <= UMBRAL_OBJETO_CERCANO_CM) {
                return DecisionElemento.APROXIMAR;
            }
        }

        return DecisionElemento.PARED;
    }

    public DecisionElemento decidirDesdeDistanciaPuntual(double distanciaCm) {
        if (distanciaCm <= 0) {
            return DecisionElemento.BUSCAR;
        }
        boolean enRango = distanciaCm >= DISTANCIA_CAPTURA_MIN_CM && distanciaCm <= DISTANCIA_CAPTURA_MAX_CM;
        CaracteristicasObjeto muestra = enRango
                ? CaracteristicasObjeto.canicaReferencia()
                : CaracteristicasObjeto.obstaculoNoCanicaReferencia();
        return resolverDecisionDesdeCaracteristicas(muestra, distanciaCm);
    }

    private synchronized void aplicarAccionParaDecision(DecisionElemento decision, double distanciaCm) {
        long ahora = System.currentTimeMillis();

        if (decision != DecisionElemento.CANICA && decision == ultimaDecisionEnviada) {
            long ventana = (decision == DecisionElemento.PARED) ? COOLDOWN_COMANDO_MS * 2 : COOLDOWN_COMANDO_MS;
            if (ahora - ultimoEnvioComandoMs < ventana) {
                return;
            }
        }

        ultimaDecisionEnviada = decision;
        ultimoEnvioComandoMs = ahora;

        switch (decision) {
            case CANICA:
                enviarComandoArduino("CMD:CAPTURAR_CANICA");
                break;
            case APROXIMAR:
                enviarComandoArduino("CMD:APROXIMAR");
                break;
            case PARED:
                enviarComandoArduino("CMD:ESQUIVAR_PARED");
                break;
            case BUSCAR:
            default:
                enviarComandoArduino("CMD:BUSCAR");
                break;
        }
        System.out.printf(Locale.US, "Clasificador -> %s (dist=%.1f cm, rangoCaptura=[%.1f..%.1f] cm)%n",
                decision, distanciaCm, DISTANCIA_CAPTURA_MIN_CM, DISTANCIA_CAPTURA_MAX_CM);
    }

    private double extraerValorDouble(String trama, String clave, double porDefecto) {
        String patron = clave + ":";
        int idx = trama.indexOf(patron);
        if (idx < 0) {
            return porDefecto;
        }
        int inicio = idx + patron.length();
        int fin = trama.indexOf(';', inicio);
        String token = (fin >= 0) ? trama.substring(inicio, fin) : trama.substring(inicio);
        try {
            return Double.parseDouble(token.trim());
        } catch (NumberFormatException e) {
            return porDefecto;
        }
    }

    // =====================================================
    // INICIALIZAR Y ENTRENAR RED NEURONAL
    // =====================================================

    private void inicializarRed() {
        File archivo = new File(ARCHIVO_RED);

        if (archivo.exists() && archivo.length() > 0) {
            try {
                NeuralNetwork<?> cargada = NeuralNetwork.load(ARCHIVO_RED);
                if (cargada != null && cargada.getInputsCount() == 4 && cargada.getOutputsCount() == 2) {
                    this.redNeuronal = cargada;
                    System.out.println("Red neuronal cargada correctamente desde " + ARCHIVO_RED + ".");
                    return;
                }
            } catch (Exception e) {
                System.out.println("No se pudo cargar la red neuronal (" + e.getMessage() + "). Se entrenará una nueva.");
            }
        }

        entrenarRed();
    }

    public synchronized void reentrenarRed() {
        File archivo = new File(ARCHIVO_RED);
        if (archivo.exists()) {
            archivo.delete();
        }
        entrenarRed();
    }

    private void entrenarRed() {
        System.out.println("Entrenando red neuronal de clasificación de canicas y paredes...");

        DataSet conjuntoEntrenamiento = new DataSet(4, 2);

        // --- Muestras validas de CANICA (salida: {1.0, 0.0}) ---
        agregarCanica(conjuntoEntrenamiento, 15.0, 3.8, 0.95, 0.93);
        agregarCanica(conjuntoEntrenamiento, 16.0, 4.5, 0.97, 0.95);
        agregarCanica(conjuntoEntrenamiento, 17.0, 4.2, 0.96, 0.94);
        agregarCanica(conjuntoEntrenamiento, 18.0, 5.2, 0.99, 0.96);
        agregarCanica(conjuntoEntrenamiento, 19.0, 5.8, 0.99, 0.98);
        agregarCanica(conjuntoEntrenamiento, 20.0, 6.1, 0.98, 0.94);
        agregarCanica(conjuntoEntrenamiento, 21.0, 6.8, 0.98, 0.96);
        agregarCanica(conjuntoEntrenamiento, 22.0, 7.0, 0.96, 0.97);
        agregarCanica(conjuntoEntrenamiento, 23.0, 7.5, 0.97, 0.95);
        agregarCanica(conjuntoEntrenamiento, 18.5, 5.5, 0.97, 0.95);

        // --- Muestras de NO CANICA / PARED / OBSTACULO (salida: {0.0, 1.0}) ---
        agregarNoCanica(conjuntoEntrenamiento, 30.0, 15.0, 0.45, 0.40);
        agregarNoCanica(conjuntoEntrenamiento, 31.0, 16.5, 0.40, 0.35);
        agregarNoCanica(conjuntoEntrenamiento, 32.0, 17.5, 0.35, 0.35);
        agregarNoCanica(conjuntoEntrenamiento, 33.5, 19.0, 0.30, 0.30);
        agregarNoCanica(conjuntoEntrenamiento, 35.0, 21.0, 0.25, 0.25);
        agregarNoCanica(conjuntoEntrenamiento, 28.0, 14.0, 0.50, 0.45);
        agregarNoCanica(conjuntoEntrenamiento,  5.0,  1.0, 0.55, 0.30);
        agregarNoCanica(conjuntoEntrenamiento,  7.0,  4.0, 0.45, 0.25);
        agregarNoCanica(conjuntoEntrenamiento,  8.0,  8.0, 0.50, 0.65);
        agregarNoCanica(conjuntoEntrenamiento, 10.0, 12.0, 0.55, 0.40);
        agregarNoCanica(conjuntoEntrenamiento, 12.0,  2.0, 0.60, 0.20);
        agregarNoCanica(conjuntoEntrenamiento, 27.0, 10.0, 0.65, 0.55);

        MultiLayerPerceptron mlp = new MultiLayerPerceptron(TransferFunctionType.SIGMOID, 4, 10, 2);

        MomentumBackpropagation regla = new MomentumBackpropagation();
        regla.setLearningRate(0.25);
        regla.setMomentum(0.5);
        regla.setMaxIterations(4500);
        regla.setMaxError(0.01);

        mlp.setLearningRule(regla);
        mlp.learn(conjuntoEntrenamiento);

        this.redNeuronal = mlp;
        System.out.printf(
                Locale.US,
                "Entrenamiento finalizado (iteraciones: %d, error total: %.5f).%n",
                regla.getCurrentIteration(),
                regla.getTotalNetworkError()
        );

        try {
            redNeuronal.save(ARCHIVO_RED);
            System.out.println("Red neuronal guardada en: " + ARCHIVO_RED);
        } catch (Exception e) {
            System.out.println("Error guardando la red: " + e.getMessage());
        }
    }

    // =====================================================
    // NORMALIZACION Y CARGA DE MUESTRAS
    // =====================================================

    private double[] normalizarEntradas(double diametro, double peso, double redondez, double densidad) {
        return new double[]{
            normalizar(diametro, MIN_DIAMETRO, MAX_DIAMETRO),
            normalizar(peso, MIN_PESO, MAX_PESO),
            normalizar(redondez, MIN_REDONDEZ, MAX_REDONDEZ),
            normalizar(densidad, MIN_DENSIDAD, MAX_DENSIDAD)
        };
    }

    private double[] normalizarEntradas(CaracteristicasObjeto objeto) {
        return normalizarEntradas(
                objeto.getDiametro(),
                objeto.getPeso(),
                objeto.getRedondez(),
                objeto.getDensidad()
        );
    }

    private double normalizar(double valor, double min, double max) {
        if (!Double.isFinite(valor) || max <= min) {
            return 0.0;
        }
        double norm = (valor - min) / (max - min);
        if (norm < 0.0) return 0.0;
        if (norm > 1.0) return 1.0;
        return norm;
    }

    private void agregarCanica(DataSet conjunto, double diametro, double peso, double redondez, double densidad) {
        conjunto.add(normalizarEntradas(diametro, peso, redondez, densidad), new double[]{1.0, 0.0});
    }

    private void agregarNoCanica(DataSet conjunto, double diametro, double peso, double redondez, double densidad) {
        conjunto.add(normalizarEntradas(diametro, peso, redondez, densidad), new double[]{0.0, 1.0});
    }

    // =====================================================
    // CLASIFICAR Y OBTENER SALIDA
    // =====================================================

    public synchronized String clasificar(CaracteristicasObjeto objeto) {
        double[] salida = obtenerSalida(objeto);
        if (salida[0] > salida[1] && salida[0] >= UMBRAL_CONFIANZA_MINIMA) {
            return "CANICA";
        }
        return "NO CANICA";
    }

    public synchronized double[] obtenerSalida(CaracteristicasObjeto objeto) {
        if (redNeuronal == null || objeto == null) {
            return new double[]{0.0, 1.0};
        }

        double[] entrada = normalizarEntradas(objeto);
        for (double v : entrada) {
            if (!Double.isFinite(v)) {
                return new double[]{0.0, 1.0};
            }
        }

        redNeuronal.setInput(entrada);
        redNeuronal.calculate();
        double[] rawOutput = redNeuronal.getOutput();
        if (rawOutput == null || rawOutput.length < 2) {
            return new double[]{0.0, 1.0};
        }
        return new double[]{rawOutput[0], rawOutput[1]};
    }
}