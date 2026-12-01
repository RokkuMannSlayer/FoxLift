package com.mycompany.foxlift;

import com.fazecast.jSerialComm.SerialPort;
import java.io.BufferedReader;
import java.io.File;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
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

    // Medidas caracteristicas de una canica valida
    private static final double CANICA_DIAMETRO_REF = 19.0;
    private static final double CANICA_PESO_REF     = 5.8;
    private static final double CANICA_REDONDEZ_REF = 0.97;
    private static final double CANICA_DENSIDAD_REF = 0.95;

    // Umbrales de distancia y anti-bucle (cm y ms)
    private static final double UMBRAL_OBJETO_CERCANO_CM = 30.0;
    private static final double UMBRAL_PARED_SECTOR_CM   = 26.0;
    private static final double DISTANCIA_CAPTURA_MAX_CM = 12.0;
    private static final double UMBRAL_CONFIANZA_MINIMA  = 0.50;
    private static final long   COOLDOWN_COMANDO_MS      = 650L;

    private NeuralNetwork<?> redNeuronal;
    private SerialPort puertoSerial;
    private OutputStream salidaSerial;
    private volatile boolean escuchando = false;
    private Thread hiloLectura;

    private DecisionElemento ultimaDecisionEnviada = null;
    private long ultimoEnvioComandoMs = 0L;

    public ClasificadorCanica() {
        inicializarRed();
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

        this.hiloLectura = new Thread(this::bucleEscuchaArduino, "Arduino-Clasificador-Listener");
        this.hiloLectura.setDaemon(true);
        this.hiloLectura.start();

        System.out.println("Conectado a Arduino en " + elegido.getSystemPortName() + " @ " + elegido.getBaudRate());
        return true;
    }

    public synchronized void enviarComandoArduino(String comando) {
        if (puertoSerial == null || !puertoSerial.isOpen() || salidaSerial == null || comando == null) {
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
    // DECISION DE CANICA VS PARED (SIN ESQUIVE CONSTANTE)
    // =====================================================

    public DecisionElemento procesarLineaArduino(String linea) {
        if (linea == null || linea.isEmpty()) {
            return DecisionElemento.BUSCAR;
        }

        if (linea.startsWith("ANALISIS;")) {
            double izq = extraerValorDouble(linea, "IZQ", -1.0);
            double cen = extraerValorDouble(linea, "CEN", -1.0);
            double der = extraerValorDouble(linea, "DER", -1.0);

            DecisionElemento decision = decidirDesdeBarrido(izq, cen, der);
            aplicarAccionParaDecision(decision, cen);
            return decision;
        }

        if (linea.startsWith("TELEMETRIA;") && linea.contains("ESTADO:ELEMENTO_DETECTADO")) {
            double s1 = extraerValorDouble(linea, "S1", -1.0);
            if (s1 > 0 && s1 <= DISTANCIA_CAPTURA_MAX_CM) {
                DecisionElemento decision = decidirDesdeDistanciaPuntual(s1);
                aplicarAccionParaDecision(decision, s1);
                return decision;
            }
        }

        return DecisionElemento.BUSCAR;
    }

    public DecisionElemento decidirDesdeBarrido(double distIzq, double distCen, double distDer) {
        boolean paredIzq = distIzq > 0 && distIzq <= UMBRAL_PARED_SECTOR_CM;
        boolean paredCen = distCen > 0 && distCen <= UMBRAL_PARED_SECTOR_CM;
        boolean paredDer = distDer > 0 && distDer <= UMBRAL_PARED_SECTOR_CM;

        // Solo es PARED si hay deteccion cercana en los 3 sectores o un bloque ancho continuo en los 3
        boolean superficiePared = paredIzq && paredCen && paredDer
                && Math.abs(distIzq - distCen) <= 7.0
                && Math.abs(distDer - distCen) <= 7.0;

        if (superficiePared || (paredIzq && paredCen && paredDer)) {
            return DecisionElemento.PARED;
        }

        boolean hayObjeto = (distCen > 0 && distCen <= UMBRAL_OBJETO_CERCANO_CM)
                || (distIzq > 0 && distIzq <= UMBRAL_OBJETO_CERCANO_CM)
                || (distDer > 0 && distDer <= UMBRAL_OBJETO_CERCANO_CM);

        if (!hayObjeto) {
            return DecisionElemento.BUSCAR;
        }

        double distReferencia = (distCen > 0) ? distCen : ((distIzq > 0) ? distIzq : distDer);
        int sectoresOcupados = ((distIzq > 0 && distIzq <= UMBRAL_OBJETO_CERCANO_CM) ? 1 : 0)
                + ((distCen > 0 && distCen <= UMBRAL_OBJETO_CERCANO_CM) ? 1 : 0)
                + ((distDer > 0 && distDer <= UMBRAL_OBJETO_CERCANO_CM) ? 1 : 0);

        // Medidas consistentes con una canica cuando ocupa 1 o 2 sectores puntuales
        double diametroEstimado = (sectoresOcupados <= 2) ? CANICA_DIAMETRO_REF : 32.0;
        double pesoEstimado     = (sectoresOcupados <= 2) ? CANICA_PESO_REF     : 16.0;
        double redondezEstimada = (sectoresOcupados <= 2) ? CANICA_REDONDEZ_REF : 0.40;
        double densidadEstimada = (sectoresOcupados <= 2) ? CANICA_DENSIDAD_REF : 0.35;

        CaracteristicasObjeto muestra = new CaracteristicasObjeto(
                diametroEstimado, pesoEstimado, redondezEstimada, densidadEstimada
        );

        String etiqueta = clasificar(muestra);
        if ("CANICA".equals(etiqueta)) {
            if (distReferencia > 0 && distReferencia <= DISTANCIA_CAPTURA_MAX_CM) {
                return DecisionElemento.CANICA;
            }
            return DecisionElemento.APROXIMAR;
        }

        return DecisionElemento.PARED;
    }

    public DecisionElemento decidirDesdeDistanciaPuntual(double distanciaCm) {
        if (distanciaCm <= 0) {
            return DecisionElemento.BUSCAR;
        }
        CaracteristicasObjeto muestra = new CaracteristicasObjeto(
                CANICA_DIAMETRO_REF, CANICA_PESO_REF, CANICA_REDONDEZ_REF, CANICA_DENSIDAD_REF
        );
        String etiqueta = clasificar(muestra);
        if ("CANICA".equals(etiqueta) && distanciaCm <= DISTANCIA_CAPTURA_MAX_CM) {
            return DecisionElemento.CANICA;
        }
        return DecisionElemento.APROXIMAR;
    }

    private synchronized void aplicarAccionParaDecision(DecisionElemento decision, double distanciaCm) {
        long ahora = System.currentTimeMillis();
        boolean esPrioritaria = (decision == DecisionElemento.CANICA || decision == DecisionElemento.PARED);

        // Evita inundar el Arduino con comandos repetidos mientras ejecuta una accion
        if (!esPrioritaria && decision == ultimaDecisionEnviada && (ahora - ultimoEnvioComandoMs < COOLDOWN_COMANDO_MS)) {
            return;
        }
        if (decision == DecisionElemento.PARED && ultimaDecisionEnviada == DecisionElemento.PARED
                && (ahora - ultimoEnvioComandoMs < COOLDOWN_COMANDO_MS * 2)) {
            return;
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
        System.out.printf(Locale.US, "Java decidió -> %s (dist=%.1f cm)%n", decision, distanciaCm);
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
    // INICIALIZAR RED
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

    // =====================================================
    // ENTRENAR RED
    // =====================================================

    private void entrenarRed() {
        System.out.println("Entrenando red neuronal de clasificación de canicas...");

        DataSet conjuntoEntrenamiento = new DataSet(4, 2);

        // CANICAS: tamano intermedio (~15-23), peso moderado, alta redondez y densidad
        agregarCanica(conjuntoEntrenamiento, 16.0, 4.5, 0.97, 0.95);
        agregarCanica(conjuntoEntrenamiento, 18.0, 5.2, 0.99, 0.96);
        agregarCanica(conjuntoEntrenamiento, 20.0, 6.1, 0.98, 0.94);
        agregarCanica(conjuntoEntrenamiento, 22.0, 7.0, 0.96, 0.97);
        agregarCanica(conjuntoEntrenamiento, 15.0, 3.8, 0.95, 0.93);
        agregarCanica(conjuntoEntrenamiento, 19.0, 5.8, 0.99, 0.98);
        agregarCanica(conjuntoEntrenamiento, 23.0, 7.5, 0.97, 0.95);
        agregarCanica(conjuntoEntrenamiento, 17.0, 4.2, 0.96, 0.94);
        agregarCanica(conjuntoEntrenamiento, 21.0, 6.8, 0.98, 0.96);

        // NO CANICAS / PAREDES: objetos muy chicos/grandes, baja redondez o combinaciones atipicas
        agregarNoCanica(conjuntoEntrenamiento, 5.0, 1.0, 0.60, 0.30);
        agregarNoCanica(conjuntoEntrenamiento, 30.0, 15.0, 0.70, 0.50);
        agregarNoCanica(conjuntoEntrenamiento, 10.0, 12.0, 0.55, 0.40);
        agregarNoCanica(conjuntoEntrenamiento, 28.0, 3.0, 0.65, 0.30);
        agregarNoCanica(conjuntoEntrenamiento, 8.0, 8.0, 0.50, 0.70);
        agregarNoCanica(conjuntoEntrenamiento, 30.0, 18.0, 0.40, 0.80);
        agregarNoCanica(conjuntoEntrenamiento, 12.0, 2.0, 0.70, 0.20);
        agregarNoCanica(conjuntoEntrenamiento, 27.0, 10.0, 0.75, 0.60);
        agregarNoCanica(conjuntoEntrenamiento, 7.0, 4.0, 0.45, 0.25);

        MultiLayerPerceptron mlp = new MultiLayerPerceptron(TransferFunctionType.SIGMOID, 4, 8, 2);

        MomentumBackpropagation regla = new MomentumBackpropagation();
        regla.setLearningRate(0.25);
        regla.setMomentum(0.5);
        regla.setMaxIterations(4000);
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